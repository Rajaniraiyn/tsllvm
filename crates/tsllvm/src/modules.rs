//! Closed-world linking for disk-backed entry points.

pub(crate) mod builtins;
pub(crate) mod commonjs;
mod dynamic;
mod requests;
mod resolution;

use std::collections::{HashMap, HashSet};
use std::fmt::Write as _;
use std::fs;
use std::path::Path;

use oxc_allocator::Allocator;
use oxc_semantic::Scoping;
use oxc_span::{SourceType, Span};
use oxc_syntax::symbol::SymbolId;

use crate::codegen::{self, CompileError};
use crate::{analyze, hints::Hints, line_col, parse_as, source_type};
use builtins::{Builtin, Intrinsic};
use resolution::{File, Mode, Resolution, Target};

pub(crate) type ModuleId = usize;

#[derive(Clone, Debug, PartialEq, Eq)]
pub(crate) enum Binding {
    Slot {
        name: String,
        lexical_name: Option<String>,
    },
    Namespace(ModuleId),
    BuiltinObject(ModuleId),
    Intrinsic(ModuleId, &'static str, Intrinsic),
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
    dependencies: Vec<ModuleId>,
    requires: HashMap<(u32, u32), ModuleId>,
    wrapper: commonjs::Wrapper,
}

struct Source {
    file: File,
    text: String,
    kind: SourceType,
    record: Record,
    parent: Option<(ModuleId, Span)>,
}

enum Module {
    Source(Box<Source>),
    Builtin(String, &'static Builtin),
}

pub(crate) struct Graph {
    modules: Vec<Module>,
    files: HashMap<File, ModuleId>,
    builtins: HashMap<String, ModuleId>,
    resolution: Resolution,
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

pub(crate) fn commonjs_exports(id: ModuleId) -> String {
    format!("mod{id}.exports")
}

pub(crate) fn compile(path: &Path, text: &str) -> Result<String, Vec<String>> {
    let file = File::from_path(path).map_err(|e| vec![e])?;
    let mut graph = Graph {
        modules: Vec::new(),
        files: HashMap::new(),
        builtins: HashMap::new(),
        resolution: Resolution::new(),
    };
    graph.load(file, text.to_owned(), None)?;
    graph.emit()
}

impl Graph {
    fn source(&self, id: ModuleId) -> &Source {
        let Module::Source(source) = &self.modules[id] else {
            unreachable!()
        };
        source
    }

    fn location(&self, id: ModuleId, span: Span) -> String {
        let source = self.source(id);
        let (line, col) = line_col(&source.text, span.start);
        format!("{}:{line}:{col}", source.file.path.display())
    }

    fn error(&self, id: ModuleId, span: Span, message: &str) -> Vec<String> {
        let mut result = format!("{}: {message}", self.location(id, span));
        let mut next = self.source(id).parent;
        while let Some((parent, at)) = next {
            let _ = write!(result, "\n  imported from {}", self.location(parent, at));
            next = self.source(parent).parent;
        }
        vec![result]
    }

    fn goal(file: &File, text: &str) -> Result<SourceType, String> {
        let module = match file.path.extension().and_then(|ext| ext.to_str()) {
            Some("mjs" | "mts") => Some(true),
            Some("cjs" | "cts") => Some(false),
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
        } else if file
            .path
            .components()
            .any(|part| part.as_os_str() == "node_modules")
        {
            kind.with_commonjs(true)
        } else {
            let arena = Allocator::default();
            let commonjs = parse_as(&arena, text, kind.with_commonjs(true));
            let reparsed = if commonjs.diagnostics.is_empty() {
                let semantic = analyze(&commonjs);
                !semantic.diagnostics.is_empty()
                    || commonjs::wrapper_declaration(semantic.semantic.scoping()).is_some_and(
                        |sym| {
                            semantic
                                .semantic
                                .scoping()
                                .symbol_flags(sym)
                                .is_block_scoped()
                        },
                    )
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
            kind: kind.as_ref().copied().unwrap_or_default(),
            record: Record::default(),
            parent,
        })));
        let kind = kind.map_err(|e| self.error(id, Span::default(), &e))?;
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
            return Err(self.error(id, Span::new(start, start), &e.to_string()));
        }
        let semantic = analyze(&parsed);
        if let Some(e) = semantic.diagnostics.first() {
            let start = e.labels.first().map_or(0, |l| l.offset());
            return Err(self.error(id, Span::new(start, start), &e.to_string()));
        }
        let scoping = semantic.semantic.scoping();
        if kind.is_commonjs()
            && let Some(sym) = commonjs::wrapper_declaration(scoping)
        {
            let name = scoping.symbol_name(sym);
            let message = if scoping.symbol_flags(sym).is_block_scoped() {
                format!(
                    "SyntaxError: Identifier {name:?} has already been declared in the CommonJS wrapper"
                )
            } else {
                format!("not supported yet: redeclaring CommonJS wrapper parameter {name:?}")
            };
            return Err(self.error(id, scoping.symbol_span(sym), &message));
        }
        let record = requests::collect(self, id, &parsed.program, semantic.semantic.scoping())?;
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
        match target {
            Target::File(file) => {
                if let Some(&target) = self.files.get(&file) {
                    return Ok(target);
                }
                let text = fs::read_to_string(&file.path)
                    .map_err(|e| self.error(id, span, &format!("{}: {e}", file.path.display())))?;
                self.load(file, text, Some((id, span)))
            }
            Target::Builtin(name) => {
                if let Some(&target) = self.builtins.get(&name) {
                    return Ok(target);
                }
                let builtin = builtins::lookup(&name).ok_or_else(|| {
                    self.error(
                        id,
                        span,
                        &format!("not supported yet: built-in module {name:?}"),
                    )
                })?;
                let target = self.modules.len();
                self.builtins.insert(name.clone(), target);
                self.modules.push(Module::Builtin(name, builtin));
                Ok(target)
            }
        }
    }

    fn module_name(&self, id: ModuleId) -> &str {
        match &self.modules[id] {
            Module::Source(source) => source.file.url.as_str(),
            Module::Builtin(name, _) => name,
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
            let Module::Builtin(_, builtin) = &self.modules[id] else {
                unreachable!()
            };
            if name == "default" && builtin.default_is_module_object {
                return Resolve::Binding(Binding::BuiltinObject(id));
            }
            return builtin
                .exports
                .iter()
                .find_map(|&(key, intrinsic)| {
                    (name == key)
                        .then_some(Resolve::Binding(Binding::Intrinsic(id, key, intrinsic)))
                })
                .unwrap_or(Resolve::Missing);
        };
        if source.kind.is_commonjs() && matches!(name, "default" | "module.exports") {
            return if source.record.wrapper.replaces_exports {
                Resolve::Binding(Binding::Slot {
                    name: default_name(id),
                    lexical_name: None,
                })
            } else {
                Resolve::Missing
            };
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
            lexical_name: (flags.is_block_scoped() || flags.is_const_variable())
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

    pub(crate) fn builtin_member(
        &self,
        id: ModuleId,
        name: &str,
        span: Span,
    ) -> Result<Binding, CompileError> {
        let Module::Builtin(module, builtin) = &self.modules[id] else {
            unreachable!()
        };
        builtin
            .exports
            .iter()
            .find_map(|&(key, intrinsic)| {
                (name == key).then_some(Binding::Intrinsic(id, key, intrinsic))
            })
            .ok_or_else(|| CompileError {
                span,
                message: format!("unsupported built-in export {name:?} in {module}"),
            })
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

    pub(crate) fn is_commonjs(&self, id: ModuleId) -> bool {
        matches!(&self.modules[id], Module::Source(source) if source.kind.is_commonjs())
    }

    pub(crate) fn cjs_replaces_exports(&self, id: ModuleId) -> bool {
        self.is_commonjs(id) && self.source(id).record.wrapper.replaces_exports
    }

    pub(crate) fn dependencies(&self, id: ModuleId) -> impl Iterator<Item = ModuleId> + '_ {
        self.source(id)
            .record
            .dependencies
            .iter()
            .copied()
            .filter(|id| matches!(self.modules[*id], Module::Source(_)))
    }

    pub(crate) fn builtin(&self, id: ModuleId) -> bool {
        matches!(self.modules[id], Module::Builtin(..))
    }

    pub(crate) fn require_target(&self, id: ModuleId, span: Span) -> Option<ModuleId> {
        self.source(id)
            .record
            .requires
            .get(&(span.start, span.end))
            .copied()
    }

    pub(crate) fn require_value(
        &self,
        id: ModuleId,
        target: ModuleId,
        span: Span,
    ) -> Result<Binding, CompileError> {
        let unsupported_value = |construct| CompileError {
            span,
            message: format!(
                "not supported yet: {construct} from {}",
                self.module_name(target)
            ),
        };
        if self.builtin(target) {
            return Ok(Binding::BuiltinObject(target));
        }
        if self.is_commonjs(target) {
            if !self.cjs_replaces_exports(target) || self.reaches(target, id, &mut HashSet::new()) {
                return Err(unsupported_value(
                    "observing the initial or partial CommonJS exports object",
                ));
            }
            return Ok(Binding::Slot {
                name: commonjs_exports(target),
                lexical_name: None,
            });
        }
        match self.member(target, "module.exports", span)? {
            Some(binding) => Ok(binding),
            None => Err(unsupported_value(
                "require(esm) namespace escaping as a value",
            )),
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
            .chain(self.source(from).record.requires.values().copied())
            .any(|next| self.reaches(next, to, seen))
    }

    fn validate_loaders(&self) -> Result<(), Vec<String>> {
        for (id, module) in self.modules.iter().enumerate() {
            let Module::Source(source) = module else {
                continue;
            };
            let mut requires: Vec<_> = source.record.requires.iter().collect();
            requires.sort_unstable();
            for (&(start, end), &target) in requires {
                if !self.is_commonjs(target) && self.reaches(target, id, &mut HashSet::new()) {
                    return Err(self.error(
                        id,
                        Span::new(start, end),
                        "ERR_REQUIRE_CYCLE_MODULE: require() of an ES module in a cycle",
                    ));
                }
            }
        }
        Ok(())
    }

    fn emit(&self) -> Result<String, Vec<String>> {
        let entry = self.source(0);
        if self.modules.len() == 1 && entry.kind.is_commonjs() && !entry.record.wrapper.used {
            let arena = Allocator::default();
            let parsed = parse_as(&arena, &entry.text, entry.kind);
            let semantic = analyze(&parsed);
            let hints = Hints::for_file(&entry.file.path, &entry.text);
            return codegen::emit_module_with_hints(
                &parsed.program,
                semantic.semantic.scoping(),
                hints,
            )
            .map_err(|e| self.error(0, e.span, &e.message));
        }
        self.validate_loaders()?;
        let order: Vec<_> = (0..self.modules.len())
            .filter(|&id| !self.builtin(id))
            .collect();
        let mut out = String::new();
        let linked = order
            .iter()
            .map(|&id| self.link(id))
            .collect::<Result<Vec<_>, _>>()?;
        let mut emitter = codegen::GraphEmitter::new();
        for linked in &linked {
            let id = linked.id;
            let source = self.source(id);
            let arena = Allocator::default();
            let parsed = parse_as(&arena, &source.text, source.kind);
            let semantic = analyze(&parsed);
            let hints = Hints::for_file(&source.file.path, &source.text);
            let emitted = emitter
                .emit(&parsed.program, semantic.semantic.scoping(), hints, linked)
                .map_err(|e| self.error(id, e.span, &e.message))?;
            out.push_str(&emitted);
        }
        emitter
            .finish(&mut out, &order)
            .map_err(|(id, e)| self.error(id, e.span, &e.message))?;
        Ok(out)
    }
}
