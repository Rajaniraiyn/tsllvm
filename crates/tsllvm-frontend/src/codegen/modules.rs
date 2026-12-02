//! Emit module instantiation, evaluation and statically linked accesses.

use super::*;
use crate::modules::{self, Graph, Linked, LinkedBinding, ModuleId};

pub(crate) struct GraphEmitter {
    flow: ErrorFlow,
    drives_dispatcher: bool,
    test262_host: bool,
}

impl GraphEmitter {
    pub(crate) fn new(test262_host: bool) -> Self {
        Self {
            flow: ErrorFlow::new(Vec::new()),
            drives_dispatcher: false,
            test262_host,
        }
    }

    pub(crate) fn emit<'a>(
        &mut self,
        program: &'a Program<'a>,
        scoping: &Scoping,
        hints: Hints,
        linked: &Linked<'_>,
        path: &Path,
    ) -> Result<String> {
        let legacy = annex_b::prepare(program, scoping);
        let locations = Locations::new(path, program.source_text);
        let mut module =
            closures::analyze(program, scoping, Some(linked), legacy.as_ref(), locations)?;
        module.hints = hints;
        module.test262_host = self.test262_host;
        let display_path = if linked.graph.is_commonjs(linked.id) {
            Some(linked.graph.source_path(linked.id).display().to_string())
        } else {
            Some(linked.graph.url(linked.id).to_owned())
        };
        module.throw_display_path = display_path;
        self.drives_dispatcher |= module.has_dynamic_constructor
            || module.has_eval
            || async_functions::needs_dispatcher(program, scoping);
        self.flow.module = linked.id;
        module.function_base = self.flow.add_functions(module.arities().chain([0, 0]));
        module.emit_linked(program, &mut self.flow)
    }

    pub(crate) fn drives_dispatcher(&self, graph: &Graph) -> bool {
        self.drives_dispatcher
            || graph.uses_dispatcher_builtin()
            || graph.uses_module_evaluation_table()
            || graph.uses_commonjs_circular_exports()
    }

    pub(crate) fn finish(
        mut self,
        out: &mut String,
        graph: &Graph,
        order: &[ModuleId],
    ) -> std::result::Result<(), (ModuleId, CompileError)> {
        let async_modules = graph.uses_module_evaluation_table();
        self.drives_dispatcher = self.drives_dispatcher(graph);
        commonjs::emit_module_prototype(out, graph, order, &mut self.flow);
        commonjs_prelink::emit(out, graph, order);
        namespaces::emit_namespaces(out, graph, &mut self.flow);
        out.push_str(&self.flow.dynamic_functions);
        self.flow.regexps.emit(out);
        let mut entry = String::new();
        entry.push_str("func.func @tsjs_main() {\n");
        if self.drives_dispatcher {
            entry.push_str("    dyn.async.install\n");
            process::emit_entry(&mut entry, graph.entry_path());
        }
        if self.test262_host {
            test262::emit_host_start(&mut entry, &self.flow);
        }
        self.flow.validate()?;
        for &id in order {
            let _ = writeln!(entry, "    func.call @mod{id}.init() : () -> ()");
        }
        if async_modules {
            async_modules::register(&mut entry, graph, order);
            if !graph.is_commonjs(0) {
                let prelink = graph.needs_commonjs_prelink(0);
                if prelink {
                    commonjs_prelink::emit_gate(&mut entry, 0, "^link_error", "^linked");
                }
                entry.push_str("    dyn.module.entry 0\n    dyn.async.drain true\n    return\n");
                if prelink {
                    entry.push_str("  ^link_error:\n    dyn.report_exception {esm_startup}\n");
                }
                entry.push_str("}\n");
                Location::Named("module entry").template(out, &entry);
                return Ok(());
            }
        }
        entry.push_str(
            "    %result = func.call @mod0.load() : () -> !dyn.value\n\
             \x20   %failed = dyn.is_exception %result\n\
             \x20   cf.cond_br %failed, ^error, ^done\n\
             \x20 ^done:\n",
        );
        if self.drives_dispatcher {
            let _ = writeln!(entry, "    dyn.async.drain {}", !graph.is_commonjs(0));
        }
        entry.push_str("    return\n  ^error:\n    dyn.report_exception");
        if graph.is_module(0) {
            entry.push_str(" {esm_startup}");
        }
        entry.push_str("\n}\n");
        Location::Named("module entry").template(out, &entry);
        Ok(())
    }
}

impl Module<'_, '_> {
    fn emit_linked(&self, program: &Program<'_>, flow: &mut ErrorFlow) -> Result<String> {
        let linked = self.linked.expect("module emission");
        let mut out = String::new();
        self.emit_globals(&mut out, flow);
        let default = modules::default_name(linked.id);
        let commonjs = linked.graph.is_commonjs(linked.id);
        let mut init = FnGen::new(self, 0, flow);
        init.body_id = self.function_base + self.fns.len();
        for stmt in &program.body {
            if let Statement::ExportDefaultDeclaration(decl) = stmt {
                match &decl.declaration {
                    ExportDefaultDeclarationKind::FunctionDeclaration(f) if f.id.is_some() => {}
                    ExportDefaultDeclarationKind::FunctionDeclaration(f) => {
                        self.locations
                            .at(decl.span)
                            .op(&mut out, format_args!("dyn.global @{default}"));
                        let value = init.with_span(f.span, |g| {
                            g.make_closure(self.closures.expressions[&f.span.start], "default")
                        });
                        init.store_global(&default, &value);
                    }
                    ExportDefaultDeclarationKind::ClassDeclaration(class) if class.id.is_some() => {
                    }
                    ExportDefaultDeclarationKind::TSInterfaceDeclaration(_) => {}
                    _ => {
                        self.locations
                            .at(decl.span)
                            .op(&mut out, format_args!("dyn.global @{default} {{lexical}}"));
                    }
                }
            }
        }
        if !commonjs {
            init.hoist_functions(&program.body);
        }
        let _ = writeln!(
            out,
            "func.func @mod{}.init() {{\n{}    return\n}}",
            linked.id, init.body
        );
        let observes_realm = self.test262_host || linked.graph.observes_realm();
        if let Some(json) = linked.graph.json_source(linked.id) {
            self.emit_json_module(&mut out, flow, json);
        } else {
            for idx in 0..self.fns.len() {
                out.push_str(&self.emit_fn(idx, program, flow, observes_realm)?);
            }
        }
        if commonjs {
            self.emit_commonjs_loader(&mut out, flow)?;
        } else if !linked.graph.uses_module_evaluation_table() {
            let mut loader = String::new();
            emit_loader(&mut loader, linked);
            Location::Named("ES module loader").template(&mut out, &loader);
        }
        if linked.graph.uses_module_evaluation_table() {
            async_modules::emit_loader(&mut out, linked.graph, linked.id);
        }
        if linked.graph.has_esm_require_record(linked.id) {
            self.emit_esm_require_record(&mut out, flow)?;
        }
        flow.connect(
            Flow::Exception(self.function_base, None),
            Flow::ModuleException(linked.id),
        );
        for dependency in linked.graph.dependencies(linked.id) {
            flow.connect(
                Flow::ModuleException(dependency),
                Flow::ModuleException(linked.id),
            );
        }
        Ok(out)
    }
}

/// A loader can be entered both from the ESM evaluation walk and from a
/// require() site. Mark it before descending so a back edge cannot run its
/// body again. A failing CJS evaluation evicts its cache entry; an ESM
/// evaluation error is cached and rethrown on later loads.
fn emit_loader(out: &mut String, linked: &Linked<'_>) {
    let id = linked.id;
    let _ = writeln!(
        out,
        "dyn.global @mod{id}.started\ndyn.global @mod{id}.failed\ndyn.global @mod{id}.error"
    );
    let _ = writeln!(out, "func.func @mod{id}.load() -> !dyn.value {{");
    let _ = writeln!(
        out,
        "    %started = dyn.global_ref @mod{id}.started\n    %status = dyn.load %started\n    %seen = dyn.truthy %status"
    );
    let _ = writeln!(out, "    %failed = dyn.global_ref @mod{id}.failed");
    out.push_str("    cf.cond_br %seen, ^cached, ^start\n");
    out.push_str("  ^start:\n    %yes = dyn.bool true\n    dyn.store %yes, %started\n");
    if linked.graph.needs_commonjs_prelink(id) {
        commonjs_prelink::emit_gate(out, id, "^error", "^linked");
    }
    for (index, builtin) in linked.graph.static_builtins(id).into_iter().enumerate() {
        let link = linked.graph.builtin_descriptor(builtin).link();
        let _ = writeln!(
            out,
            "    %builtin{index} = {link}
    %builtinError{index} = dyn.is_exception %builtin{index}
    cf.cond_br %builtinError{index}, ^error, ^builtinNext{index}
  ^builtinNext{index}:"
        );
    }
    for (index, dependency) in linked.graph.dependencies(id).enumerate() {
        let thunk = if linked.graph.is_commonjs(dependency) {
            "import"
        } else {
            "load"
        };
        let _ = writeln!(
            out,
            r#"    %dependency{index} = func.call @mod{dependency}.{thunk}() : () -> !dyn.value
    %depError{index} = dyn.is_exception %dependency{index}
    cf.cond_br %depError{index}, ^error, ^next{index}
  ^next{index}:"#
        );
    }
    let _ = writeln!(
        out,
        "    %result = func.call @mod{id}.eval() : () -> !dyn.value\n    %bodyError = dyn.is_exception %result\n    cf.cond_br %bodyError, ^error, ^done"
    );
    out.push_str("  ^error:\n");
    let _ = writeln!(out, "    %errorSlot = dyn.global_ref @mod{id}.error");
    out.push_str("    %error = dyn.take_exception\n    dyn.store %error, %errorSlot\n    dyn.store %yes, %failed\n");
    for peer in linked.graph.esm_peers(id) {
        // A dependency that finished earlier in the active SCC still shares
        // the evaluation error. Modules that were never entered remain linked.
        let _ = writeln!(
            out,
            r#"    %peerStart{peer} = dyn.global_ref @mod{peer}.started
    %peerStatus{peer} = dyn.load %peerStart{peer}
    %peerSeen{peer} = dyn.truthy %peerStatus{peer}
    cf.cond_br %peerSeen{peer}, ^fail{peer}, ^after{peer}
  ^fail{peer}:
    %peerFailed{peer} = dyn.global_ref @mod{peer}.failed
    %peerError{peer} = dyn.global_ref @mod{peer}.error
    dyn.store %yes, %peerFailed{peer}
    dyn.store %error, %peerError{peer}
    cf.br ^after{peer}
  ^after{peer}:"#
        );
    }
    out.push_str("    dyn.raise %error\n");
    out.push_str("    dyn.return_exception\n");
    out.push_str("  ^cached:\n    %failure = dyn.load %failed\n    %hasError = dyn.truthy %failure\n    cf.cond_br %hasError, ^rethrow, ^done\n  ^rethrow:\n");
    let _ = writeln!(
        out,
        "    %saved = dyn.global_ref @mod{id}.error\n    %thrown = dyn.load %saved\n    dyn.raise %thrown"
    );
    out.push_str("    dyn.return_exception\n");
    out.push_str(
        "  ^done:\n    %undefined = dyn.undefined\n    return %undefined : !dyn.value\n}\n",
    );
}

pub(super) fn hoistable<'b, 'a>(stmt: &'b Statement<'a>) -> Option<&'b Function<'a>> {
    match stmt {
        Statement::FunctionDeclaration(f) => Some(f),
        Statement::ExportDeclaration(d) => match &d.declaration {
            Declaration::FunctionDeclaration(f) => Some(f),
            _ => None,
        },
        Statement::ExportDefaultDeclaration(d) => match &d.declaration {
            ExportDefaultDeclarationKind::FunctionDeclaration(f) => Some(f),
            _ => None,
        },
        _ => None,
    }
}

impl<'m, 'a, 's> FnGen<'m, 'a, 's> {
    pub(super) fn binding_flow(&self, sym: SymbolId) -> Flow {
        match &self.m.bindings[&sym] {
            Binding::Global { name, .. } => Flow::Global(name.clone()),
            _ => Flow::Binding(self.m.function_base, sym),
        }
    }

    pub(super) fn module_id(&self) -> ModuleId {
        self.flow.module
    }

    pub(super) fn function_id(&self, idx: usize) -> usize {
        self.m.function_base + idx
    }

    pub(super) fn linked_body(&mut self, stmts: &[Statement<'_>]) -> Result<()> {
        if self.m.is_commonjs() {
            self.function_body(stmts)
        } else {
            self.emit_resource_scoped_statements(stmts)
        }
    }

    pub(super) fn require_call(
        &mut self,
        c: &CallExpression<'_>,
        need_value: bool,
    ) -> Result<Option<String>> {
        let Some(linked) = self.m.linked else {
            return Ok(None);
        };
        let Some(target) = linked.graph.require_target(linked.id, c.span) else {
            return Ok(None);
        };
        self.require_value(target, c.span, need_value, None)
            .map(Some)
    }

    pub(super) fn require_value(
        &mut self,
        target: ModuleId,
        span: Span,
        need_value: bool,
        parent: Option<&str>,
    ) -> Result<String> {
        let linked = self.m.linked.expect("linked require");
        if linked.graph.builtin(target) {
            let builtin = linked.graph.builtin_descriptor(target);
            if builtin.property_alias {
                let value = self.op(builtin.require_property_alias());
                self.check_builtin_exception(&value);
                return Ok(value);
            }
        }
        let loaded = self.load_required_module(target, parent);
        if !need_value {
            return Ok(self.undefined());
        }
        if linked.graph.is_commonjs(target)
            || (parent.is_some() && linked.graph.has_esm_require_record(target))
        {
            let value = loaded.expect("CommonJS loader result");
            self.flow
                .connect(Flow::Property(b"exports".to_vec()), self.value_flow(&value));
            return Ok(value);
        }
        let binding = if linked.graph.builtin(target) {
            LinkedBinding::BuiltinObject(target)
        } else {
            linked.graph.esm_require_value(target, span)?
        };
        self.read_module_binding(&binding, span)
    }

    fn load_required_module(&mut self, target: ModuleId, parent: Option<&str>) -> Option<String> {
        let linked = self.m.linked.expect("linked require");
        if linked.graph.builtin(target) {
            return None;
        }
        let op = if let Some(parent) = parent.filter(|_| {
            linked.graph.is_commonjs(target) || linked.graph.has_esm_require_record(target)
        }) {
            format!("func.call @mod{target}.load_from({parent}) : (!dyn.value) -> !dyn.value")
        } else if linked.graph.require_needs_cycle_check(target) {
            let origin = linked.graph.filename(linked.id).unwrap_or_default();
            let origin = self.string(origin.as_bytes());
            self.check_mixed_require_cycle(target, &origin);
            let tla = linked.graph.reaches_top_level_await(target);
            format!("dyn.module.require {target}, {tla} from {origin}")
        } else {
            format!("func.call @mod{target}.load() : () -> !dyn.value")
        };
        let result = self.op(op);
        self.check_module_exception(&result, target);
        Some(result)
    }

    pub(super) fn module_statement(&mut self, stmt: &Statement<'_>) -> Result<()> {
        if let Statement::ExportDeclaration(export) = stmt
            && let Declaration::TSEnumDeclaration(decl) = &export.declaration
            && decl.declare
        {
            return Ok(());
        }
        let Some(linked) = self.m.linked else {
            return unsupported(
                stmt.span(),
                "module syntax requires a disk-backed entry point",
            );
        };
        match stmt {
            Statement::ExportDeclaration(d) => match &d.declaration {
                Declaration::VariableDeclaration(v) => self.var_decl(v),
                Declaration::ClassDeclaration(class) => self.class_decl(class),
                Declaration::FunctionDeclaration(_)
                | Declaration::TSInterfaceDeclaration(_)
                | Declaration::TSTypeAliasDeclaration(_) => Ok(()),
                _ => unsupported(d.span, "this export declaration"),
            },
            Statement::ExportDefaultDeclaration(d)
                if let ExportDefaultDeclarationKind::ClassDeclaration(class) = &d.declaration =>
            {
                if class.id.is_some() {
                    self.class_decl(class)
                } else {
                    let value = self.class_value(class, "default")?;
                    self.store_global(&modules::default_name(linked.id), &value);
                    Ok(())
                }
            }
            Statement::ExportDefaultDeclaration(d) if d.declaration.is_expression() => {
                let value = self.named_expr(d.declaration.to_expression(), "default")?;
                self.store_global(&modules::default_name(linked.id), &value);
                Ok(())
            }
            _ => Ok(()),
        }
    }

    pub(super) fn store_global(&mut self, name: &str, value: &str) {
        let slot = self.op(format!("dyn.global_ref @{name}"));
        self.line(format!("dyn.store {value}, {slot}"));
        self.flow
            .connect(self.value_flow(value), Flow::Global(name.into()));
    }

    pub(super) fn import_binding(&self, id: &IdentifierReference<'_>) -> Option<&LinkedBinding> {
        self.m.linked?.imports.get(&self.symbol(id)?)
    }

    pub(super) fn module_member(
        &self,
        object: &Expression<'_>,
        property: &str,
        span: Span,
    ) -> Result<Option<LinkedBinding>> {
        let object = unwrap(object);
        let Expression::Identifier(id) = object else {
            return Ok(None);
        };
        let Some(kind) = self.import_binding(id) else {
            return Ok(None);
        };
        let linked = self.m.linked.expect("linked import");
        match *kind {
            LinkedBinding::Namespace(target) => linked.graph.member(target, property, span),
            _ => Ok(None),
        }
    }

    pub(super) fn read_module_binding(
        &mut self,
        binding: &LinkedBinding,
        span: Span,
    ) -> Result<String> {
        match binding {
            LinkedBinding::Slot { name, lexical_name } => {
                let slot = self.op(format!("dyn.global_ref @{name}"));
                let value = self.op(format!("dyn.load {slot}"));
                self.flow
                    .connect(Flow::Global(name.clone()), self.value_flow(&value));
                Ok(match lexical_name {
                    Some(name) => self.check_init(&value, name, true, None),
                    None => value,
                })
            }
            LinkedBinding::Namespace(id) | LinkedBinding::RequireNamespace(id) => self
                .namespace_value(
                    namespaces::Namespace {
                        id: *id,
                        require_facade: matches!(binding, LinkedBinding::RequireNamespace(_)),
                    },
                    span,
                ),
            LinkedBinding::BuiltinObject(id) => {
                let linked = self.m.linked.expect("linked built-in binding");
                let builtin = linked.graph.builtin_descriptor(*id);
                if !builtin.has_default {
                    return unsupported(span, &format!("CommonJS value of {}", builtin.name));
                }
                Ok(self.op(builtin.access(0)))
            }
            LinkedBinding::BuiltinExport(id, slot) => {
                if self.ffi_dlopen_binding(binding) {
                    return unsupported(span, "node:ffi dlopen used as a value");
                }
                let linked = self.m.linked.expect("linked built-in binding");
                let builtin = linked.graph.builtin_descriptor(*id);
                let value = self.op(builtin.access(*slot));
                builtin_modules::connect_export(self.flow, builtin, *slot, self.value_flow(&value));
                Ok(value)
            }
        }
    }

    pub(super) fn linked_receiver(&mut self, member: &MemberExpression<'_>) -> Result<String> {
        let object = unwrap(member.object());
        let binding = match object {
            Expression::Identifier(id) => self.import_binding(id).cloned(),
            Expression::CallExpression(call) => {
                if let Some(linked) = self.m.linked
                    && let Some(target) = linked.graph.require_target(linked.id, call.span)
                    && !linked.graph.builtin(target)
                    && !linked.graph.is_commonjs(target)
                {
                    Some(linked.graph.esm_require_value(target, member.span())?)
                } else {
                    None
                }
            }
            _ => None,
        };
        match binding {
            Some(LinkedBinding::Namespace(target))
                if self.m.linked.is_some_and(|linked| {
                    linked.graph.builtin(target)
                        && !linked.graph.builtin_descriptor(target).has_default
                }) =>
            {
                // The supported named-only exports are native functions that
                // ignore their receiver. There is no user-visible default.
                Ok(self.undefined())
            }
            Some(binding @ (LinkedBinding::Namespace(_) | LinkedBinding::RequireNamespace(_))) => {
                self.read_module_binding(&binding, member.span())
            }
            _ => Ok(self.undefined()),
        }
    }

    pub(super) fn linked_member(
        &mut self,
        member: &MemberExpression<'_>,
    ) -> Result<Option<String>> {
        let Some((object, name)) = objects::literal_member_key(member) else {
            return Ok(None);
        };
        self.read_module_member(unwrap(object), name, member.span())
    }

    pub(super) fn read_module_member(
        &mut self,
        object: &Expression<'_>,
        property: &str,
        span: Span,
    ) -> Result<Option<String>> {
        if matches!(object, Expression::ImportMeta(_))
            && let Some(linked) = self.m.linked
        {
            let graph = linked.graph;
            let value = match property {
                "url" => Some(graph.url(linked.id)),
                "filename" => graph.filename(linked.id),
                "dirname" => graph.dirname(linked.id),
                _ => None,
            }
            .ok_or_else(|| CompileError {
                span,
                message: format!("not supported yet: import.meta.{property}"),
            })?;
            return Ok(Some(self.string(value.as_bytes())));
        }
        if let Expression::CallExpression(call) = object
            && let Some(linked) = self.m.linked
            && let Some(target) = linked.graph.require_target(linked.id, call.span)
            && linked.graph.builtin(target)
            && !linked.graph.builtin_descriptor(target).has_default
        {
            linked.graph.member(target, property, span)?;
            let builtin = linked.graph.builtin_descriptor(target);
            let object = self.op(builtin.access(0));
            let key = self.string(property.as_bytes());
            return Ok(Some(self.object_get(&object, &key, span)));
        }
        if let Expression::CallExpression(call) = object
            && let Some(linked) = self.m.linked
            && let Some(target) = linked.graph.require_target(linked.id, call.span)
            && !linked.graph.is_commonjs(target)
            && !linked.graph.builtin(target)
        {
            let binding = linked.graph.esm_require_value(target, span)?;
            if matches!(
                binding,
                LinkedBinding::Namespace(_) | LinkedBinding::RequireNamespace(_)
            ) {
                self.load_required_module(target, None);
                if property == "__esModule" && matches!(binding, LinkedBinding::RequireNamespace(_))
                {
                    return Ok(Some(self.bounded("dyn.bool true".into(), 4)));
                }
                return match linked.graph.member(target, property, span)? {
                    Some(binding) => self.read_module_binding(&binding, span).map(Some),
                    None => Ok(Some(self.undefined())),
                };
            }
        }
        if let Some(binding) = self.module_member(object, property, span)? {
            return self.read_module_binding(&binding, span).map(Some);
        }
        if let Expression::Identifier(id) = unwrap(object)
            && matches!(self.import_binding(id), Some(LinkedBinding::Namespace(_)))
        {
            return Ok(Some(self.undefined()));
        }
        Ok(None)
    }
}
