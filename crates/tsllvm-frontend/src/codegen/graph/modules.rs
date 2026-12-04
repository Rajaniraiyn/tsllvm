//! Emit module instantiation, evaluation and statically linked accesses.

use super::*;
use crate::modules::{Linked, LinkedBinding, ModuleId};

impl Module<'_, '_> {
    pub(super) fn emit_linked(
        &self,
        program: &Program<'_>,
        flow: &mut ErrorFlow,
    ) -> Result<String> {
        let linked = self.linked.expect("module emission");
        let mut out = String::new();
        self.emit_globals(&mut out, flow);
        let default = default_name(linked.id);
        let commonjs = linked.graph.is_commonjs(linked.id);
        let mut init = FnGen::new(self, 0, flow);
        init.body_id = self.function_base + self.fns.len();
        for stmt in &program.body {
            if let Statement::ExportDefaultDeclaration(decl) = stmt {
                match &decl.declaration {
                    ExportDefaultDeclarationKind::FunctionDeclaration(f) if f.id.is_some() => {}
                    ExportDefaultDeclarationKind::FunctionDeclaration(f) => {
                        self.locations.at(decl.span).op(
                            &mut out,
                            format_args!(
                                "{dyn_op_global} @{default}",
                                dyn_op_global = crate::dyn_ops::DynOp::Global
                            ),
                        );
                        let value = init.with_span(f.span, |g| {
                            g.make_closure(self.closures.expressions[&f.span.start], "default")
                        });
                        init.store_global(&default, &value);
                    }
                    ExportDefaultDeclarationKind::ClassDeclaration(class) if class.id.is_some() => {
                    }
                    ExportDefaultDeclarationKind::TSInterfaceDeclaration(_) => {}
                    _ => {
                        self.locations.at(decl.span).op(
                            &mut out,
                            format_args!(
                                "{dyn_op_global} @{default} {{lexical}}",
                                dyn_op_global = crate::dyn_ops::DynOp::Global
                            ),
                        );
                    }
                }
            }
        }
        if !commonjs && !self.script_goal {
            init.hoist_functions(&program.body);
        }
        FunctionBuilder::new(&format!("mod{}.init", linked.id)).begin(&mut out);
        out.push_str(&init.body);
        FunctionBuilder::return_void(&mut out);
        FunctionBuilder::end(&mut out, None);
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
        } else if !self.script_goal && !linked.graph.uses_module_evaluation_table() {
            let mut loader = String::new();
            emit_loader(&mut loader, linked);
            Location::Named("ES module loader").template(&mut out, &loader);
        }
        if !self.script_goal && linked.graph.uses_module_evaluation_table() {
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
        "{dyn_op_global} @mod{id}.started\n{dyn_op_global} @mod{id}.failed\n{dyn_op_global} @mod{id}.error",
        dyn_op_global = crate::dyn_ops::DynOp::Global
    );
    FunctionBuilder::dyn_value(&format!("mod{id}.load"))
        .closed(true)
        .begin(out);
    let _ = writeln!(
        out,
        "    %started = {dyn_op_global_ref} @mod{id}.started\n    %status = {dyn_op_load} %started\n    %seen = {dyn_op_truthy} %status",
        dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef,
        dyn_op_load = crate::dyn_ops::DynOp::Load,
        dyn_op_truthy = crate::dyn_ops::DynOp::Truthy
    );
    let _ = writeln!(
        out,
        "    %failed = {dyn_op_global_ref} @mod{id}.failed",
        dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef
    );
    out.push_str("    cf.cond_br %seen, ^cached, ^start\n");
    out.push_str(concat!(
        "  ^start:\n    %yes = ",
        dyn_op_name!(Bool),
        " true\n    ",
        dyn_op_name!(Store),
        " %yes, %started\n"
    ));
    if linked.graph.needs_commonjs_prelink(id) {
        commonjs::prelink::emit_gate(out, id, "^error", "^linked");
    }
    for (index, builtin) in linked.graph.static_builtins(id).into_iter().enumerate() {
        let link = linked.graph.builtin_descriptor(builtin).link();
        let _ = writeln!(
            out,
            "    %builtin{index} = {link}
    %builtinError{index} = {dyn_op_is_exception} %builtin{index}
    cf.cond_br %builtinError{index}, ^error, ^builtinNext{index}
  ^builtinNext{index}:",
            dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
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
    %depError{index} = {dyn_op_is_exception} %dependency{index}
    cf.cond_br %depError{index}, ^error, ^next{index}
  ^next{index}:"#,
            dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
        );
    }
    let _ = writeln!(
        out,
        "    %result = func.call @mod{id}.eval() : () -> !dyn.value\n    %bodyError = {dyn_op_is_exception} %result\n    cf.cond_br %bodyError, ^error, ^done",
        dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
    );
    out.push_str("  ^error:\n");
    let _ = writeln!(
        out,
        "    %errorSlot = {dyn_op_global_ref} @mod{id}.error",
        dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef
    );
    out.push_str(concat!(
        "    %error = ",
        dyn_op_name!(TakeException),
        "\n    ",
        dyn_op_name!(Store),
        " %error, %errorSlot\n    ",
        dyn_op_name!(Store),
        " %yes, %failed\n"
    ));
    for peer in linked.graph.esm_peers(id) {
        // A dependency that finished earlier in the active SCC still shares
        // the evaluation error. Modules that were never entered remain linked.
        let _ = writeln!(
            out,
            r#"    %peerStart{peer} = {dyn_op_global_ref} @mod{peer}.started
    %peerStatus{peer} = {dyn_op_load} %peerStart{peer}
    %peerSeen{peer} = {dyn_op_truthy} %peerStatus{peer}
    cf.cond_br %peerSeen{peer}, ^fail{peer}, ^after{peer}
  ^fail{peer}:
    %peerFailed{peer} = {dyn_op_global_ref} @mod{peer}.failed
    %peerError{peer} = {dyn_op_global_ref} @mod{peer}.error
    {dyn_op_store} %yes, %peerFailed{peer}
    {dyn_op_store} %error, %peerError{peer}
    cf.br ^after{peer}
  ^after{peer}:"#,
            dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef,
            dyn_op_load = crate::dyn_ops::DynOp::Load,
            dyn_op_truthy = crate::dyn_ops::DynOp::Truthy,
            dyn_op_store = crate::dyn_ops::DynOp::Store
        );
    }
    out.push_str(concat!("    ", dyn_op_name!(Raise), " %error\n"));
    out.push_str(concat!("    ", dyn_op_name!(ReturnException), "\n"));
    out.push_str(concat!(
        "  ^cached:\n    %failure = ",
        dyn_op_name!(Load),
        " %failed\n    %hasError = ",
        dyn_op_name!(Truthy),
        " %failure\n    cf.cond_br %hasError, ^rethrow, ^done\n  ^rethrow:\n"
    ));
    let _ = writeln!(
        out,
        "    %saved = {dyn_op_global_ref} @mod{id}.error\n    %thrown = {dyn_op_load} %saved\n    {dyn_op_raise} %thrown",
        dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef,
        dyn_op_load = crate::dyn_ops::DynOp::Load,
        dyn_op_raise = crate::dyn_ops::DynOp::Raise
    );
    out.push_str(concat!("    ", dyn_op_name!(ReturnException), "\n"));
    out.push_str(concat!(
        "  ^done:\n    %undefined = ",
        dyn_op_name!(Undefined),
        "\n    return %undefined : !dyn.value\n"
    ));
    FunctionBuilder::end(out, None);
}

pub(in crate::codegen) fn hoistable<'b, 'a>(stmt: &'b Statement<'a>) -> Option<&'b Function<'a>> {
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
    pub(in crate::codegen) fn binding_flow(&self, sym: SymbolId) -> Flow {
        match &self.m.bindings[&sym] {
            Binding::Global { name, .. } => Flow::Global(name.clone()),
            _ => Flow::Binding(self.m.function_base, sym),
        }
    }

    pub(in crate::codegen) fn module_id(&self) -> ModuleId {
        self.flow.module
    }

    pub(in crate::codegen) fn function_id(&self, idx: usize) -> usize {
        self.m.function_base + idx
    }

    pub(in crate::codegen) fn linked_body(&mut self, stmts: &[Statement<'_>]) -> Result<()> {
        if self.m.is_commonjs() {
            self.function_body(stmts)
        } else {
            self.emit_resource_scoped_statements(stmts)
        }
    }

    pub(in crate::codegen) fn require_call(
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
            format!(
                "{dyn_op_module_require} {target}, {tla} from {origin}",
                dyn_op_module_require = crate::dyn_ops::DynOp::ModuleRequire
            )
        } else {
            format!("func.call @mod{target}.load() : () -> !dyn.value")
        };
        let result = self.op(op);
        self.check_module_exception(&result, target);
        Some(result)
    }

    pub(in crate::codegen) fn module_statement(&mut self, stmt: &Statement<'_>) -> Result<()> {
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
                    self.store_global(&default_name(linked.id), &value);
                    Ok(())
                }
            }
            Statement::ExportDefaultDeclaration(d) if d.declaration.is_expression() => {
                let value = self.named_expr(d.declaration.to_expression(), "default")?;
                self.store_global(&default_name(linked.id), &value);
                Ok(())
            }
            _ => Ok(()),
        }
    }

    pub(in crate::codegen) fn store_global(&mut self, name: &str, value: &str) {
        let slot = self.op(format!(
            "{dyn_op_global_ref} @{name}",
            dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef
        ));
        self.line(format!(
            "{dyn_op_store} {value}, {slot}",
            dyn_op_store = crate::dyn_ops::DynOp::Store
        ));
        self.flow
            .connect(self.value_flow(value), Flow::Global(name.into()));
    }

    pub(in crate::codegen) fn import_binding(
        &self,
        id: &IdentifierReference<'_>,
    ) -> Option<&LinkedBinding> {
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

    pub(in crate::codegen) fn read_module_binding(
        &mut self,
        binding: &LinkedBinding,
        span: Span,
    ) -> Result<String> {
        match binding {
            LinkedBinding::Slot { slot, lexical_name } => {
                let name = slot.symbol();
                let slot = self.op(format!(
                    "{dyn_op_global_ref} @{name}",
                    dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef
                ));
                let value = self.op(format!(
                    "{dyn_op_load} {slot}",
                    dyn_op_load = crate::dyn_ops::DynOp::Load
                ));
                self.flow
                    .connect(Flow::Global(name), self.value_flow(&value));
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

    pub(in crate::codegen) fn linked_receiver(
        &mut self,
        member: &MemberExpression<'_>,
    ) -> Result<String> {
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

    pub(in crate::codegen) fn linked_member(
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
                    return Ok(Some(
                        self.bounded(concat!(dyn_op_name!(Bool), " true").into(), 4),
                    ));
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
