//! Closed-world linking for disk-backed entry points.

pub(crate) mod commonjs;
mod commonjs_exports;
mod commonjs_interop;
mod dynamic;
mod requests;
mod require_analysis;
mod resolution;

use std::cell::OnceCell;
use std::collections::{BTreeMap, HashMap, HashSet};
use std::fmt::Write as _;
use std::fs;
use std::path::Path;

use oxc_allocator::Allocator;
use oxc_semantic::Scoping;
use oxc_span::{SourceType, Span};
use oxc_syntax::symbol::SymbolId;

use crate::codegen::{self, CompileError};
use crate::intrinsic_registry::{self, Builtin};
use crate::{analyze, diagnostics::LineIndex, hints::Hints, parse_as, source_type};
pub(crate) use resolution::RequireResolution;
use resolution::{File, Mode, Resolution, Target};

pub(crate) type ModuleId = usize;

#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) enum Binding {
    Slot {
        name: String,
        lexical_name: Option<String>,
    },
    Namespace(ModuleId),
    RequireNamespace(ModuleId),
    BuiltinObject(ModuleId),
    BuiltinExport(ModuleId, usize),
}

#[derive(Clone)]
enum Export {
    Local(SymbolId, Binding),
    Default { lexical: bool },
    Indirect(ModuleId, String),
    Namespace(ModuleId),
}

struct Import {
    module: ModuleId,
    name: Option<String>,
    span: Span,
}

#[derive(Default)]
struct Record {
    imports: HashMap<SymbolId, Import>,
    exports: HashMap<String, (Export, Span)>,
    stars: Vec<ModuleId>,
    dependencies: Vec<StaticDependency>,
    requires: HashMap<(u32, u32), commonjs::Require>,
    require_resolutions: BTreeMap<String, RequireResolution<String>>,
    dynamic_imports: HashMap<(u32, u32), Vec<(String, ModuleId)>>,
    wrapper: commonjs::Wrapper,
    commonjs_exports: commonjs_exports::Exports,
    observes_realm: bool,
    observes_primitive_prototypes: bool,
    observes_intl_global: bool,
    references_eval: bool,
    has_top_level_await: bool,
}

struct Source {
    file: File,
    text: String,
    lines: OnceCell<LineIndex>,
    commonjs_names: OnceCell<Vec<String>>,
    kind: SourceType,
    record: Record,
    parent: Option<(ModuleId, Span)>,
}

struct StaticDependency {
    id: ModuleId,
    specifier: String,
}

enum Module {
    Source(Box<Source>),
    Builtin(&'static Builtin),
}

pub(crate) struct Graph {
    pub ffi_link_paths: Vec<String>,
    modules: Vec<Module>,
    files: HashMap<File, ModuleId>,
    builtins: HashMap<String, ModuleId>,
    resolution: Resolution,
    esm_components: Vec<Vec<ModuleId>>,
    esm_component_ids: Vec<usize>,
    commonjs_loader_observable: bool,
    commonjs_snapshot_targets: OnceCell<HashSet<ModuleId>>,
    mixed_require_targets: HashSet<ModuleId>,
    esm_require_records: HashSet<ModuleId>,
    commonjs_circular_exports: bool,
}

#[derive(Debug)]
enum Resolve {
    Missing,
    Ambiguous,
    Binding(Binding),
}

pub(crate) struct Linked<'g> {
    pub graph: &'g Graph,
    pub id: ModuleId,
    pub imports: HashMap<SymbolId, Binding>,
    pub exports: HashSet<SymbolId>,
}

pub(crate) fn global_name(id: ModuleId, sym: SymbolId) -> String {
    format!("mod{id}.binding{}", sym.index())
}

pub(crate) fn default_name(id: ModuleId) -> String {
    format!("mod{id}.default")
}

pub(crate) fn commonjs_named(id: ModuleId, index: usize) -> String {
    format!("mod{id}.export{index}")
}

pub(crate) fn compile(
    path: &Path,
    text: &str,
    ffi_paths: &[String],
    test262_host: bool,
) -> Result<String, Vec<String>> {
    load_graph(path, text, ffi_paths)?.emit(test262_host)
}

#[cfg(any(feature = "backend", test))]
pub(crate) fn compile_library(
    path: &Path,
    text: &str,
    ffi_paths: &[String],
) -> Result<(String, String), Vec<String>> {
    let graph = load_graph(path, text, ffi_paths)?;
    let entry = graph.source(0);
    if !entry.kind.is_module() {
        return Err(graph.error(0, Span::default(), "C exports require an ES module entry"));
    }
    if !entry.record.stars.is_empty() {
        return Err(graph.error(0, Span::default(), "C exports do not support export *"));
    }
    if graph.uses_async_module_evaluation() {
        return Err(graph.error(
            0,
            Span::default(),
            "C libraries do not support top-level await",
        ));
    }
    let mut entries: Vec<_> = entry.record.exports.iter().collect();
    entries.sort_unstable_by_key(|(name, _)| *name);
    let exports = entries.into_iter().map(|(name, (export, span))| {
        let symbol = match export {
            Export::Local(symbol, _) if !entry.record.imports.contains_key(symbol) => Some(*symbol),
            _ => None,
        };
        (name.as_str(), symbol, *span)
    });
    let arena = Allocator::default();
    let parsed = parse_as(&arena, text, entry.kind);
    analyze(&parsed);
    let exports = codegen::c_exports::CExports::collect(&parsed.program, exports)
        .map_err(|e| graph.error(0, e.span, &e.message))?;
    let mut mlir = String::new();
    let mut header = String::new();
    let (emitter, order) = graph.emit_modules(&mut mlir, false)?;
    if emitter.drives_dispatcher(&graph) {
        return Err(graph.error(
            0,
            Span::default(),
            "C libraries do not support code that requires the Node dispatcher",
        ));
    }
    exports.emit(&mut mlir, &mut header);
    emitter
        .finish(&mut mlir, &graph, &order)
        .map_err(|(id, e)| graph.error(id, e.span, &e.message))?;
    Ok((mlir, header))
}

fn load_graph(path: &Path, text: &str, ffi_paths: &[String]) -> Result<Graph, Vec<String>> {
    let file = File::from_path(path).map_err(|e| vec![e])?;
    let mut graph = Graph {
        ffi_link_paths: ffi_paths.to_vec(),
        modules: Vec::new(),
        files: HashMap::new(),
        builtins: HashMap::new(),
        resolution: Resolution::new(),
        esm_components: Vec::new(),
        esm_component_ids: Vec::new(),
        commonjs_loader_observable: false,
        commonjs_snapshot_targets: OnceCell::new(),
        mixed_require_targets: HashSet::new(),
        esm_require_records: HashSet::new(),
        commonjs_circular_exports: false,
    };
    graph.load(file, text.to_owned(), None)?;
    graph.commonjs_loader_observable = graph.modules.iter().any(|module| {
        matches!(module, Module::Source(source) if source.kind.is_commonjs()
            && (source.record.wrapper.loader_observable || source.record.references_eval))
    });
    graph.find_esm_components();
    graph.commonjs_loader_observable |= graph.requires_async_esm();
    graph.mixed_require_targets = graph.find_mixed_require_targets();
    graph.esm_require_records = graph.observable_esm_require_records();
    graph.commonjs_circular_exports = graph.find_commonjs_circular_exports();
    Ok(graph)
}

#[cfg(any(feature = "backend", test))]
pub(crate) fn entry_goal(path: &Path, text: &str) -> Result<SourceType, String> {
    Graph::goal(&File::from_path(path)?, text)
}

impl Graph {
    fn source(&self, id: ModuleId) -> &Source {
        let Module::Source(source) = &self.modules[id] else {
            unreachable!()
        };
        source
    }

    pub(crate) fn entry_path(&self) -> &Path {
        &self.source(0).file.path
    }

    fn location(&self, id: ModuleId, span: Span) -> String {
        let source = self.source(id);
        source
            .lines
            .get_or_init(|| LineIndex::new(&source.text))
            .position(&source.file.path, span.start as usize)
            .to_string()
    }

    fn error(&self, id: ModuleId, span: Span, message: &str) -> Vec<String> {
        self.error_with_code(id, span, "TSL1002", message)
    }

    fn error_with_code(&self, id: ModuleId, span: Span, code: &str, message: &str) -> Vec<String> {
        let source = self.source(id);
        let mut result = source
            .lines
            .get_or_init(|| LineIndex::new(&source.text))
            .render(
                &source.file.path,
                &source.text,
                span.start as usize,
                code,
                message,
            );
        let mut next = source.parent;
        while let Some((parent, at)) = next {
            let _ = write!(result, "\n  imported from {}", self.location(parent, at));
            next = self.source(parent).parent;
        }
        vec![result]
    }

    fn goal(file: &File, text: &str) -> Result<SourceType, String> {
        let module = match file.path.extension().and_then(|ext| ext.to_str()) {
            Some("mjs" | "mts") => Some(true),
            Some("cjs" | "cts" | "json") => Some(false),
            Some("js" | "ts") | None => file.package_type()?,
            Some(ext) => return Err(format!("not supported yet: module extension `.{ext}`")),
        };
        if file
            .path
            .components()
            .any(|part| part.as_os_str() == "node_modules")
            && matches!(
                file.path.extension().and_then(|ext| ext.to_str()),
                Some("ts" | "mts" | "cts")
            )
        {
            return Err("ERR_UNSUPPORTED_NODE_MODULES_TYPE_STRIPPING".into());
        }
        let kind = source_type(&file.path, false);
        Ok(if let Some(module) = module {
            if module {
                kind.with_module(true)
            } else {
                kind.with_commonjs(true)
            }
        } else {
            let arena = Allocator::default();
            let commonjs = parse_as(&arena, text, kind.with_commonjs(true));
            // Oxc accepts module declarations under the CommonJS TypeScript goal.
            // Node detects the format after type stripping.
            if kind.is_typescript() && requests::has_runtime_module_syntax(&commonjs.program) {
                return Ok(kind.with_module(true));
            }
            let reparsed = if commonjs.diagnostics.is_empty() {
                let semantic = analyze(&commonjs);
                !semantic.diagnostics.is_empty()
                    || commonjs::wrapper_lexical_declaration(semantic.semantic.scoping()).is_some()
            } else {
                true
            };
            if reparsed {
                let module = parse_as(&arena, text, kind.with_module(true));
                if module.diagnostics.is_empty() && analyze(&module).diagnostics.is_empty() {
                    return Ok(kind.with_module(true));
                }
                let detected = parse_as(&arena, text, kind.with_unambiguous(true));
                if detected.program.source_type.is_module() {
                    return Ok(kind.with_module(true));
                }
            }
            kind.with_commonjs(true)
        })
    }

    fn load(
        &mut self,
        file: File,
        text: String,
        parent: Option<(ModuleId, Span)>,
    ) -> Result<ModuleId, Vec<String>> {
        let id = self.modules.len();
        self.files.insert(file.clone(), id);
        let kind = Self::goal(&file, &text);
        self.modules.push(Module::Source(Box::new(Source {
            file,
            text,
            lines: OnceCell::new(),
            commonjs_names: OnceCell::new(),
            kind: kind.as_ref().copied().unwrap_or_default(),
            record: Record::default(),
            parent,
        })));
        let kind = kind.map_err(|e| self.error(id, Span::default(), &e))?;
        if self.json_source(id).is_some() {
            return Ok(id);
        }
        if kind.is_commonjs() {
            let url = &self.source(id).file.url;
            if url.query().is_some() || url.fragment().is_some() {
                return Err(self.error(
                    id,
                    Span::default(),
                    "not supported yet: CommonJS file URL queries or fragments",
                ));
            }
        }
        let arena = Allocator::default();
        let text = self.source(id).text.clone();
        let parsed = parse_as(&arena, &text, kind);
        if let Some(e) = parsed.diagnostics.first() {
            let start = e.labels.first().map_or(0, |l| l.offset());
            return Err(self.error_with_code(
                id,
                Span::new(start, start),
                "TSL1001",
                &e.to_string(),
            ));
        }
        let semantic = analyze(&parsed);
        if let Some(e) = semantic.diagnostics.first() {
            let start = e.labels.first().map_or(0, |l| l.offset());
            return Err(self.error_with_code(
                id,
                Span::new(start, start),
                "TSL1001",
                &e.to_string(),
            ));
        }
        let scoping = semantic.semantic.scoping();
        if kind.is_commonjs()
            && let Some(sym) = commonjs::wrapper_lexical_declaration(scoping)
        {
            let name = scoping.symbol_name(sym);
            let message = format!(
                "SyntaxError: Identifier {name:?} has already been declared in the CommonJS wrapper"
            );
            return Err(self.error(id, scoping.symbol_span(sym), &message));
        }
        let mut record = requests::collect(self, id, &parsed.program, scoping)?;
        record.has_top_level_await =
            kind.is_module() && codegen::async_modules::has_top_level_await(&parsed.program);
        let Module::Source(source) = &mut self.modules[id] else {
            unreachable!()
        };
        source.record = record;
        Ok(id)
    }

    fn request(
        &mut self,
        id: ModuleId,
        specifier: &str,
        span: Span,
        mode: Mode,
    ) -> Result<ModuleId, Vec<String>> {
        let target = self
            .resolution
            .resolve(&self.source(id).file, specifier, mode)
            .map_err(|e| self.error(id, span, &format!("cannot resolve {specifier:?}: {e}")))?;
        self.link_target(id, target, span, mode)
    }

    fn require_request(
        &mut self,
        id: ModuleId,
        specifier: &str,
        span: Span,
    ) -> Result<RequireResolution<ModuleId>, Vec<String>> {
        match self.resolution.require(&self.source(id).file, specifier) {
            Ok(RequireResolution::Found(target)) => self
                .link_target(id, target, span, Mode::Require)
                .map(RequireResolution::Found),
            Ok(RequireResolution::Missing) => Ok(RequireResolution::Missing),
            Ok(RequireResolution::PackageError { code, message }) => {
                Ok(RequireResolution::PackageError { code, message })
            }
            Err(error) => {
                Err(self.error(id, span, &format!("cannot resolve {specifier:?}: {error}")))
            }
        }
    }

    fn link_target(
        &mut self,
        id: ModuleId,
        target: Target,
        span: Span,
        mode: Mode,
    ) -> Result<ModuleId, Vec<String>> {
        match target {
            Target::File(file) => {
                let json = file
                    .path
                    .extension()
                    .is_some_and(|extension| extension == "json");
                if json && matches!(mode, Mode::Import) {
                    return Err(self.error(
                        id,
                        span,
                        "not supported yet: importing a JSON module with ESM",
                    ));
                }
                if let Some(&target) = self.files.get(&file) {
                    return Ok(target);
                }
                let contents = fs::read(&file.path)
                    .map_err(|e| self.error(id, span, &format!("{}: {e}", file.path.display())))?;
                let text = if json {
                    String::from_utf8_lossy(&contents).into_owned()
                } else {
                    String::from_utf8(contents).map_err(|e| {
                        self.error(id, span, &format!("{}: {e}", file.path.display()))
                    })?
                };
                self.load(file, text, Some((id, span)))
            }
            Target::Builtin(name) => {
                let builtin = intrinsic_registry::builtin_module(&name).ok_or_else(|| {
                    self.error(
                        id,
                        span,
                        &format!("not supported yet: built-in module {name:?}"),
                    )
                })?;
                if let Some(&target) = self.builtins.get(builtin.name) {
                    return Ok(target);
                }
                let target = self.modules.len();
                self.builtins.insert(builtin.name.into(), target);
                self.modules.push(Module::Builtin(builtin));
                Ok(target)
            }
        }
    }

    fn module_name(&self, id: ModuleId) -> &str {
        match &self.modules[id] {
            Module::Source(source) => source.file.url.as_str(),
            Module::Builtin(builtin) => builtin.name,
        }
    }

    fn resolve_export(
        &self,
        id: ModuleId,
        name: &str,
        seen: &mut HashSet<(ModuleId, String)>,
    ) -> Resolve {
        if !seen.insert((id, name.into())) {
            return Resolve::Missing;
        }
        let Module::Source(source) = &self.modules[id] else {
            let Module::Builtin(builtin) = &self.modules[id] else {
                unreachable!()
            };
            if name == "default" && builtin.has_default {
                return Resolve::Binding(Binding::BuiltinObject(id));
            }
            return builtin
                .exports
                .iter()
                .position(|&key| name == key)
                .map_or(Resolve::Missing, |index| {
                    Resolve::Binding(Binding::BuiltinExport(id, index + 1))
                });
        };
        if source.kind.is_commonjs() {
            let slot = if matches!(name, "default" | "module.exports") {
                default_name(id)
            } else if let Some(index) = self.cjs_names(id).iter().position(|export| export == name)
            {
                commonjs_named(id, index)
            } else {
                return Resolve::Missing;
            };
            return Resolve::Binding(Binding::Slot {
                name: slot,
                lexical_name: None,
            });
        }
        let record = &source.record;
        if let Some((export, _)) = record.exports.get(name) {
            return match export {
                Export::Local(sym, binding) => {
                    if let Some(import) = record.imports.get(sym) {
                        self.resolve_import(import, seen)
                    } else {
                        Resolve::Binding(binding.clone())
                    }
                }
                Export::Default { lexical } => Resolve::Binding(Binding::Slot {
                    name: default_name(id),
                    lexical_name: lexical.then(|| "default".into()),
                }),
                Export::Indirect(target, name) => self.resolve_export(*target, name, seen),
                Export::Namespace(target) => Resolve::Binding(Binding::Namespace(*target)),
            };
        }
        if name == "default" {
            return Resolve::Missing;
        }
        let mut resolution = None;
        for &star in &record.stars {
            match self.resolve_export(star, name, seen) {
                Resolve::Missing => {}
                Resolve::Ambiguous => return Resolve::Ambiguous,
                Resolve::Binding(binding) => {
                    if resolution.as_ref().is_some_and(|prev| *prev != binding) {
                        return Resolve::Ambiguous;
                    }
                    resolution = Some(binding);
                }
            }
        }
        resolution.map_or(Resolve::Missing, Resolve::Binding)
    }

    fn local_binding(id: ModuleId, sym: SymbolId, scope: &Scoping) -> Binding {
        let flags = scope.symbol_flags(sym);
        Binding::Slot {
            name: global_name(id, sym),
            lexical_name: (flags.is_block_scoped()
                || flags.is_const_variable()
                || flags.is_class())
            .then(|| scope.symbol_name(sym).into()),
        }
    }

    fn resolve_import(&self, import: &Import, seen: &mut HashSet<(ModuleId, String)>) -> Resolve {
        match &import.name {
            Some(name) => self.resolve_export(import.module, name, seen),
            None => Resolve::Binding(Binding::Namespace(import.module)),
        }
    }

    fn link(&self, id: ModuleId) -> Result<Linked<'_>, Vec<String>> {
        let source = self.source(id);
        let mut imports = HashMap::new();
        let mut ordered: Vec<_> = source.record.imports.iter().collect();
        ordered.sort_by_key(|(_, import)| import.span.start);
        for (&sym, import) in ordered {
            let resolution = self.resolve_import(import, &mut HashSet::new());
            let binding = self.require_export(id, import, resolution)?;
            imports.insert(sym, binding);
        }
        let mut exports = HashSet::new();
        let mut ordered: Vec<_> = source.record.exports.values().collect();
        ordered.sort_by_key(|(_, span)| span.start);
        for (export, span) in ordered {
            match export {
                Export::Local(sym, _) if !imports.contains_key(sym) => {
                    exports.insert(*sym);
                }
                Export::Indirect(target, name) => {
                    let resolution = self.resolve_export(*target, name, &mut HashSet::new());
                    let import = Import {
                        module: *target,
                        name: Some(name.clone()),
                        span: *span,
                    };
                    self.require_export(id, &import, resolution)?;
                }
                _ => {}
            }
        }
        Ok(Linked {
            graph: self,
            id,
            imports,
            exports,
        })
    }

    fn require_export(
        &self,
        id: ModuleId,
        import: &Import,
        resolution: Resolve,
    ) -> Result<Binding, Vec<String>> {
        let (reason, missing_runtime) = match resolution {
            Resolve::Binding(binding) => return Ok(binding),
            Resolve::Missing if self.builtin(import.module) => {
                ("not supported yet: built-in export", true)
            }
            Resolve::Missing if self.is_commonjs(import.module) => {
                ("not supported yet: CommonJS export", true)
            }
            Resolve::Missing => ("module does not provide an export named", false),
            Resolve::Ambiguous => ("conflicting star exports for", false),
        };
        let mut error = self.error(
            id,
            import.span,
            &format!(
                "{reason} {:?} in {}",
                import.name.as_deref().unwrap_or_default(),
                self.module_name(import.module),
            ),
        );
        if !missing_runtime {
            error[0].insert_str(0, "ResolutionError: SyntaxError: ");
        }
        Err(error)
    }

    pub(crate) fn member(
        &self,
        id: ModuleId,
        name: &str,
        span: Span,
    ) -> Result<Option<Binding>, CompileError> {
        match self.resolve_export(id, name, &mut HashSet::new()) {
            Resolve::Binding(binding) => Ok(Some(binding)),
            Resolve::Missing if matches!(self.modules[id], Module::Builtin(..)) => {
                Err(CompileError {
                    span,
                    message: format!(
                        "unsupported built-in export {name:?} in {}",
                        self.module_name(id)
                    ),
                })
            }
            Resolve::Missing | Resolve::Ambiguous => Ok(None),
        }
    }

    pub(crate) fn source_location(&self, id: ModuleId, offset: usize) -> (usize, usize) {
        let source = self.source(id);
        source
            .lines
            .get_or_init(|| LineIndex::new(&source.text))
            .location(offset)
    }

    pub(crate) fn metadata(&self, id: ModuleId, name: &str) -> Option<&str> {
        let source = self.source(id);
        match name {
            "url" => Some(source.file.url.as_str()),
            "filename" => source.file.path.to_str(),
            "dirname" => source.file.path.parent()?.to_str(),
            _ => None,
        }
    }

    pub(crate) fn json_source(&self, id: ModuleId) -> Option<&str> {
        let source = self.source(id);
        source
            .file
            .path
            .extension()
            .is_some_and(|extension| extension == "json")
            .then_some(source.text.as_str())
    }

    pub(crate) fn observes_realm(&self) -> bool {
        self.modules
            .iter()
            .any(|module| matches!(module, Module::Source(source) if source.record.observes_realm))
    }

    pub(crate) fn references_eval(&self) -> bool {
        self.modules
            .iter()
            .any(|module| matches!(module, Module::Source(source) if source.record.references_eval))
    }

    pub(crate) fn observes_primitive_prototypes(&self) -> bool {
        self.modules.iter().any(|module| match module {
            Module::Source(source) => source.record.observes_primitive_prototypes,
            Module::Builtin(_) => true,
        })
    }

    pub(crate) fn observes_intl_global(&self) -> bool {
        self.modules.iter().any(
            |module| matches!(module, Module::Source(source) if source.record.observes_intl_global),
        )
    }

    pub(crate) fn is_commonjs(&self, id: ModuleId) -> bool {
        matches!(&self.modules[id], Module::Source(source) if source.kind.is_commonjs())
    }

    pub(crate) fn is_module(&self, id: ModuleId) -> bool {
        self.source(id).kind.is_module()
    }

    pub(crate) fn source_path(&self, id: ModuleId) -> &Path {
        &self.source(id).file.path
    }

    pub(crate) fn commonjs_loader_observable(&self) -> bool {
        self.commonjs_loader_observable
    }

    pub(crate) fn cjs_names(&self, id: ModuleId) -> &[String] {
        self.source(id).commonjs_names.get_or_init(|| {
            let mut names = Vec::new();
            let mut declared = HashSet::new();
            let mut visited = HashSet::new();
            let mut pending = vec![id];
            while let Some(id) = pending.pop() {
                if !self.is_commonjs(id) || !visited.insert(id) {
                    continue;
                }
                let record = &self.source(id).record;
                for name in &record.commonjs_exports.names {
                    if declared.insert(name) {
                        names.push(name.clone());
                    }
                }
                pending.extend(self.commonjs_reexports(id).rev());
            }
            names
        })
    }

    pub(crate) fn module_count(&self) -> usize {
        self.modules.len()
    }

    pub(crate) fn has_top_level_await(&self, id: ModuleId) -> bool {
        matches!(&self.modules[id], Module::Source(source) if source.record.has_top_level_await)
    }

    pub(crate) fn uses_module_evaluation_table(&self) -> bool {
        self.has_mixed_require_cycles() || self.uses_async_module_evaluation()
    }

    fn uses_async_module_evaluation(&self) -> bool {
        (0..self.modules.len()).any(|id| self.has_top_level_await(id))
    }

    pub(crate) fn reaches_top_level_await(&self, id: ModuleId) -> bool {
        fn visit(graph: &Graph, id: ModuleId, seen: &mut HashSet<ModuleId>) -> bool {
            if graph.is_commonjs(id) || !seen.insert(id) {
                return false;
            }
            graph.has_top_level_await(id)
                || graph
                    .dependencies(id)
                    .any(|dependency| visit(graph, dependency, seen))
        }
        visit(self, id, &mut HashSet::new())
    }

    pub(crate) fn dependencies(&self, id: ModuleId) -> impl Iterator<Item = ModuleId> + '_ {
        self.source(id)
            .record
            .dependencies
            .iter()
            .map(|dependency| dependency.id)
            .filter(|id| matches!(self.modules[*id], Module::Source(_)))
    }

    pub(crate) fn builtin_descriptor(&self, id: ModuleId) -> &'static Builtin {
        let Module::Builtin(builtin) = self.modules[id] else {
            unreachable!("expected built-in module");
        };
        builtin
    }

    pub(crate) fn uses_dispatcher_builtin(&self) -> bool {
        self.modules
            .iter()
            .any(|module| matches!(module, Module::Builtin(builtin) if builtin.dispatcher))
    }

    pub(crate) fn static_builtins(&self, id: ModuleId) -> Vec<ModuleId> {
        fn visit(
            graph: &Graph,
            id: ModuleId,
            seen: &mut HashSet<ModuleId>,
            order: &mut Vec<ModuleId>,
        ) {
            if !seen.insert(id) {
                return;
            }
            if graph.builtin(id) {
                order.push(id);
            } else if !graph.is_commonjs(id) {
                for dependency in &graph.source(id).record.dependencies {
                    visit(graph, dependency.id, seen, order);
                }
            }
        }
        let mut builtins = Vec::new();
        visit(self, id, &mut HashSet::new(), &mut builtins);
        builtins
    }

    pub(crate) fn builtin(&self, id: ModuleId) -> bool {
        matches!(self.modules[id], Module::Builtin(..))
    }

    pub(crate) fn dynamic_targets(&self, id: ModuleId, span: Span) -> &[(String, ModuleId)] {
        self.source(id)
            .record
            .dynamic_imports
            .get(&(span.start, span.end))
            .map_or(&[], Vec::as_slice)
    }

    pub(crate) fn dynamic_dependency_depth(&self, id: ModuleId) -> usize {
        fn depth(
            graph: &Graph,
            id: ModuleId,
            seen: &mut HashMap<ModuleId, Option<usize>>,
        ) -> Option<usize> {
            if let Some(previous) = seen.get(&id) {
                return *previous;
            }
            // Back edges join the existing link job.
            seen.insert(id, None);
            let result = if graph.builtin(id) {
                0
            } else {
                graph
                    .dependencies(id)
                    .filter_map(|dependency| depth(graph, dependency, seen))
                    .map(|depth| depth + 1)
                    .max()
                    .unwrap_or(0)
            };
            seen.insert(id, Some(result));
            Some(result)
        }
        depth(self, id, &mut HashMap::new()).unwrap_or(0)
    }

    pub(crate) fn require_target(&self, id: ModuleId, span: Span) -> Option<ModuleId> {
        if self.commonjs_loader_observable {
            return None;
        }
        self.source(id)
            .record
            .requires
            .get(&(span.start, span.end))
            .filter(|request| request.direct)
            .and_then(|request| request.targets.first()?.1.target().copied())
    }

    pub(crate) fn module_require_requests(
        &self,
        id: ModuleId,
    ) -> impl Iterator<Item = (&str, &RequireResolution<ModuleId>, Span)> {
        let mut requests: Vec<_> = self.source(id).record.requires.iter().collect();
        requests.sort_unstable_by_key(|(span, _)| **span);
        requests
            .into_iter()
            .filter(|(_, request)| self.commonjs_loader_observable || !request.direct)
            .flat_map(|(&(start, end), request)| {
                request
                    .targets
                    .iter()
                    .map(move |(name, target)| (name.as_str(), target, Span::new(start, end)))
            })
    }

    pub(crate) fn esm_require_value(
        &self,
        target: ModuleId,
        span: Span,
    ) -> Result<Binding, CompileError> {
        let facade = matches!(
            self.resolve_export(target, "default", &mut HashSet::new()),
            Resolve::Binding(_)
        ) && !matches!(
            self.resolve_export(target, "__esModule", &mut HashSet::new()),
            Resolve::Binding(_)
        );
        Ok(self.member(target, "module.exports", span)?.unwrap_or({
            if facade {
                Binding::RequireNamespace(target)
            } else {
                Binding::Namespace(target)
            }
        }))
    }

    fn export_names(
        &self,
        id: ModuleId,
        include_default: bool,
        seen: &mut HashSet<ModuleId>,
        names: &mut HashSet<String>,
    ) {
        if !seen.insert(id) {
            return;
        }
        match &self.modules[id] {
            Module::Builtin(builtin) => {
                names.extend(builtin.exports.iter().map(|name| (*name).to_owned()));
                if include_default && builtin.has_default {
                    names.insert("default".into());
                }
            }
            Module::Source(source) if source.kind.is_commonjs() => {
                names.extend(self.cjs_names(id).iter().cloned());
                names.insert("module.exports".into());
                if include_default {
                    names.insert("default".into());
                }
            }
            Module::Source(source) => {
                names.extend(
                    source
                        .record
                        .exports
                        .keys()
                        .filter(|&name| include_default || name != "default")
                        .cloned(),
                );
                for &target in &source.record.stars {
                    self.export_names(target, false, seen, names);
                }
            }
        }
    }

    pub(crate) fn namespace_entries(
        &self,
        id: ModuleId,
        facade: bool,
    ) -> Vec<(String, Option<Binding>)> {
        let mut names = HashSet::new();
        self.export_names(id, true, &mut HashSet::new(), &mut names);
        let mut entries: Vec<_> = names
            .into_iter()
            .filter_map(
                |name| match self.resolve_export(id, &name, &mut HashSet::new()) {
                    Resolve::Binding(binding) => Some((name, Some(binding))),
                    _ => None,
                },
            )
            .collect();
        if facade {
            entries.push(("__esModule".into(), None));
        }
        entries.sort_by(|(a, _), (b, _)| a.encode_utf16().cmp(b.encode_utf16()));
        entries
    }

    pub(crate) fn can_materialize_namespace(
        &self,
        id: ModuleId,
        seen: &mut HashSet<ModuleId>,
    ) -> bool {
        if self.builtin(id) {
            return self.builtin_descriptor(id).has_default;
        }
        !seen.insert(id)
            || self
                .namespace_entries(id, false)
                .iter()
                .all(|(_, binding)| match binding {
                    Some(Binding::Namespace(id)) => self.can_materialize_namespace(*id, seen),
                    _ => true,
                })
    }

    pub(crate) fn esm_peers(&self, id: ModuleId) -> impl Iterator<Item = ModuleId> + '_ {
        self.esm_components[self.esm_component_ids[id]]
            .iter()
            .copied()
            .filter(move |&peer| peer != id)
    }

    fn find_esm_components(&mut self) {
        fn postorder(
            edges: &[Vec<ModuleId>],
            node: ModuleId,
            seen: &mut [bool],
            order: &mut Vec<ModuleId>,
        ) {
            if std::mem::replace(&mut seen[node], true) {
                return;
            }
            for &next in &edges[node] {
                postorder(edges, next, seen, order);
            }
            order.push(node);
        }

        let size = self.modules.len();
        let mut forward = vec![Vec::new(); size];
        let mut reverse = vec![Vec::new(); size];
        for (id, next) in forward.iter_mut().enumerate() {
            if self.builtin(id) || self.is_commonjs(id) {
                continue;
            }
            for dependency in self.dependencies(id).filter(|&id| !self.is_commonjs(id)) {
                next.push(dependency);
                reverse[dependency].push(id);
            }
        }
        let mut order = Vec::new();
        let mut seen = vec![false; size];
        for id in 0..size {
            postorder(&forward, id, &mut seen, &mut order);
        }
        seen.fill(false);
        self.esm_component_ids.resize(size, 0);
        self.esm_components.push(Vec::new());
        for id in order.into_iter().rev() {
            if seen[id] {
                continue;
            }
            let mut component = Vec::new();
            postorder(&reverse, id, &mut seen, &mut component);
            if component.len() > 1 {
                for &member in &component {
                    self.esm_component_ids[member] = self.esm_components.len();
                }
                self.esm_components.push(component);
            }
        }
    }

    fn reaches(&self, from: ModuleId, to: ModuleId, seen: &mut HashSet<ModuleId>) -> bool {
        if from == to {
            return true;
        }
        if !seen.insert(from) || self.builtin(from) {
            return false;
        }
        self.dependencies(from)
            .chain(
                self.source(from)
                    .record
                    .requires
                    .values()
                    .flat_map(|request| {
                        request
                            .targets
                            .iter()
                            .filter_map(|(_, target)| target.target().copied())
                    }),
            )
            .any(|next| self.reaches(next, to, seen))
    }

    fn emit(&self, test262_host: bool) -> Result<String, Vec<String>> {
        let entry = self.source(0);
        if self.modules.len() == 1
            && entry.kind.is_commonjs()
            && self.json_source(0).is_none()
            && !entry.record.wrapper.used
            && entry.record.dynamic_imports.is_empty()
        {
            let arena = Allocator::default();
            let parsed = parse_as(&arena, &entry.text, entry.kind);
            let semantic = analyze(&parsed);
            let hints = Hints::for_file(
                &entry.file.path,
                &entry.text,
                &parsed.program,
                semantic.semantic.scoping(),
            );
            return codegen::emit_module_with_hints(
                &parsed.program,
                semantic.semantic.scoping(),
                hints,
                &entry.file.path,
                test262_host,
                Some(&entry.file.path),
                Some(&entry.file.path),
            )
            .map_err(|e| self.error(0, e.span, &e.message));
        }
        let mut out = String::new();
        let (emitter, order) = self.emit_modules(&mut out, test262_host)?;
        emitter
            .finish(&mut out, self, &order)
            .map_err(|(id, e)| self.error(id, e.span, &e.message))?;
        Ok(out)
    }

    fn emit_modules(
        &self,
        out: &mut String,
        test262_host: bool,
    ) -> Result<(codegen::GraphEmitter, Vec<ModuleId>), Vec<String>> {
        let order: Vec<_> = (0..self.modules.len())
            .filter(|&id| !self.builtin(id))
            .collect();
        let linked = order
            .iter()
            .map(|&id| self.link(id))
            .collect::<Result<Vec<_>, _>>()?;
        let mut emitter = codegen::GraphEmitter::new(test262_host);
        for linked in &linked {
            let id = linked.id;
            let source = self.source(id);
            let arena = Allocator::default();
            let text = if self.json_source(id).is_some() {
                ""
            } else {
                &source.text
            };
            let parsed = parse_as(&arena, text, source.kind);
            let semantic = analyze(&parsed);
            let hints = Hints::for_file(
                &source.file.path,
                &source.text,
                &parsed.program,
                semantic.semantic.scoping(),
            );
            let emitted = emitter
                .emit(
                    &parsed.program,
                    semantic.semantic.scoping(),
                    hints,
                    linked,
                    &source.file.path,
                )
                .map_err(|e| self.error(id, e.span, &e.message))?;
            out.push_str(&emitted);
        }
        Ok((emitter, order))
    }
}
