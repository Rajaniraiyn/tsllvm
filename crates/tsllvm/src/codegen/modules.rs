//! Emit module instantiation, evaluation and statically linked accesses.

use super::*;
use crate::modules::{self, Binding as LinkedBinding, Linked, ModuleId, builtins::Intrinsic};

pub(crate) struct GraphEmitter {
    flow: ErrorFlow,
}

impl GraphEmitter {
    pub(crate) fn new() -> Self {
        Self {
            flow: ErrorFlow::new(Vec::new()),
        }
    }

    pub(crate) fn emit<'a>(
        &mut self,
        program: &'a Program<'a>,
        scoping: &Scoping,
        hints: Hints,
        linked: &Linked<'_>,
    ) -> Result<String> {
        let legacy = annex_b::prepare(program, scoping);
        let mut module = closures::analyze(program, scoping, Some(linked), legacy.as_ref())?;
        module.hints = hints;
        self.flow.module = linked.id;
        module.function_base = self.flow.add_functions(module.arities().chain([0, 0]));
        module.emit_linked(program, &mut self.flow)
    }

    pub(crate) fn finish(
        mut self,
        out: &mut String,
        graph: &crate::modules::Graph,
        order: &[ModuleId],
    ) -> std::result::Result<(), (ModuleId, CompileError)> {
        namespaces::emit_namespaces(out, graph, &mut self.flow);
        self.flow.intrinsics.emit(out);
        self.flow.validate()?;
        out.push_str("func.func @tsjs_main() {\n");
        for &id in order {
            let _ = writeln!(out, "    func.call @mod{id}.init() : () -> ()");
        }
        out.push_str(
            "    %result = func.call @mod0.load() : () -> !dyn.value\n\
             \x20   %failed = dyn.is_exception %result\n\
             \x20   cf.cond_br %failed, ^error, ^done\n\
             \x20 ^done:\n    return\n\
             \x20 ^error:\n    dyn.report_exception\n}\n",
        );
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
                        let _ = writeln!(out, "dyn.global @{default}");
                        let value =
                            init.make_closure(self.closures.expressions[&f.span.start], "default");
                        init.store_global(&default, &value);
                    }
                    ExportDefaultDeclarationKind::ClassDeclaration(class) if class.id.is_some() => {
                    }
                    ExportDefaultDeclarationKind::TSInterfaceDeclaration(_) => {}
                    _ => {
                        let _ = writeln!(out, "dyn.global @{default}");
                        let hole = init.hole();
                        init.store_global(&default, &hole);
                    }
                }
            }
        }
        let mut lexicals: Vec<_> = self
            .bindings
            .iter()
            .filter_map(|(&sym, b)| {
                matches!(b, Binding::Global { lexical: true, .. }).then_some(sym)
            })
            .collect();
        lexicals.sort_unstable();
        for sym in lexicals {
            let hole = init.hole();
            init.store_binding(sym, &hole);
        }
        if !commonjs {
            init.hoist_functions(&program.body);
        }
        let _ = writeln!(
            out,
            "func.func @mod{}.init() {{\n{}    return\n}}",
            linked.id, init.body
        );
        for idx in 0..self.fns.len() {
            out.push_str(&self.emit_fn(idx, program, flow)?);
        }
        if commonjs {
            self.emit_commonjs_loader(&mut out, flow);
        } else {
            emit_loader(&mut out, linked);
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
    out.push_str("    %token = dyn.exception_token\n    return %token : !dyn.value\n");
    out.push_str("  ^cached:\n    %failure = dyn.load %failed\n    %hasError = dyn.truthy %failure\n    cf.cond_br %hasError, ^rethrow, ^done\n  ^rethrow:\n");
    let _ = writeln!(
        out,
        "    %saved = dyn.global_ref @mod{id}.error\n    %thrown = dyn.load %saved\n    dyn.raise %thrown"
    );
    out.push_str("    %cachedToken = dyn.exception_token\n    return %cachedToken : !dyn.value\n");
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
            _ => Flow::Binding(self.module_id(), sym),
        }
    }

    pub(super) fn module_id(&self) -> ModuleId {
        self.m.linked.map_or(0, |m| m.id)
    }

    pub(super) fn function_id(&self, idx: usize) -> usize {
        self.m.function_base + idx
    }

    pub(super) fn linked_body(&mut self, stmts: &[Statement<'_>]) -> Result<()> {
        if self.m.is_commonjs() {
            self.function_body(stmts)
        } else {
            self.emit_stmts(stmts)
        }
    }

    pub(super) fn module_this(&mut self, span: Span) -> Result<String> {
        if self.m.is_commonjs() {
            Ok("%receiver".into())
        } else if self.m.module_goal {
            Ok(self.undefined())
        } else {
            unsupported(span, "top-level `this`")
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
        let loaded = self.load_required_module(target);
        if !need_value {
            return Ok(Some(self.undefined()));
        }
        if linked.graph.is_commonjs(target) {
            let value = loaded.expect("CommonJS loader result");
            self.flow
                .connect(Flow::Property(b"exports".to_vec()), self.value_flow(&value));
            return Ok(Some(value));
        }
        let binding = if linked.graph.builtin(target) {
            LinkedBinding::BuiltinObject(target)
        } else {
            linked.graph.esm_require_value(target, c.span)?
        };
        self.read_module_binding(&binding, c.span).map(Some)
    }

    fn load_required_module(&mut self, target: ModuleId) -> Option<String> {
        let linked = self.m.linked.expect("linked require");
        if linked.graph.builtin(target) {
            return None;
        }
        let result = self.op(format!("func.call @mod{target}.load() : () -> !dyn.value"));
        self.check_module_exception(&result, target);
        Some(result)
    }

    pub(super) fn module_statement(&mut self, stmt: &Statement<'_>) -> Result<()> {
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
        if let Expression::CallExpression(call) = object
            && let Some(linked) = self.m.linked
            && let Some(target) = linked.graph.require_target(linked.id, call.span)
            && linked.graph.builtin(target)
        {
            return linked
                .graph
                .builtin_member(target, property, span)
                .map(Some);
        }
        let Expression::Identifier(id) = object else {
            return Ok(None);
        };
        let Some(kind) = self.import_binding(id) else {
            return Ok(None);
        };
        let linked = self.m.linked.expect("linked import");
        match *kind {
            LinkedBinding::Namespace(target) => linked.graph.member(target, property, span),
            LinkedBinding::BuiltinObject(target) => linked
                .graph
                .builtin_member(target, property, span)
                .map(Some),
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
                    Some(name) => self.check_init(&value, name),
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
            LinkedBinding::BuiltinObject(_) => {
                unsupported(span, "built-in module object escaping as a value")
            }
            LinkedBinding::Intrinsic(_, name, intrinsic) => {
                Ok(self.intrinsic_value(name, *intrinsic))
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
        if let Some((name, intrinsic, mutable)) = self.member_intrinsic(member)? {
            return Ok(Some(self.console_member_value(name, intrinsic, mutable)));
        }
        match member {
            MemberExpression::StaticMemberExpression(m) if !m.optional => {
                self.read_module_member(unwrap(&m.object), m.property.name.as_str(), m.span)
            }
            MemberExpression::ComputedMemberExpression(m) if !m.optional => {
                if let Expression::StringLiteral(key) = unwrap(&m.expression)
                    && let Some(name) = key.value.as_str()
                {
                    return self.read_module_member(unwrap(&m.object), name, m.span);
                }
                Ok(None)
            }
            _ => Ok(None),
        }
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
            let value = linked
                .graph
                .metadata(linked.id, property)
                .ok_or_else(|| CompileError {
                    span,
                    message: format!("not supported yet: import.meta.{property}"),
                })?;
            return Ok(Some(self.string(value.as_bytes())));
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
                self.load_required_module(target);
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

    pub(super) fn intrinsic_callee(
        &self,
        callee: &Expression<'_>,
    ) -> Result<Option<(&'static str, Intrinsic, bool)>> {
        if let Expression::Identifier(id) = callee
            && let Some(LinkedBinding::Intrinsic(_, name, intrinsic)) = self.import_binding(id)
        {
            return Ok(Some((name, *intrinsic, false)));
        }
        match callee.as_member_expression() {
            Some(member) => self.member_intrinsic(member),
            None => Ok(None),
        }
    }

    pub(super) fn member_intrinsic(
        &self,
        member: &MemberExpression<'_>,
    ) -> Result<Option<(&'static str, Intrinsic, bool)>> {
        let key = match member {
            MemberExpression::StaticMemberExpression(m) if !m.optional => m.property.name.as_str(),
            MemberExpression::ComputedMemberExpression(m) if !m.optional => {
                let Expression::StringLiteral(s) = unwrap(&m.expression) else {
                    return Ok(None);
                };
                let Some(key) = s.value.as_str() else {
                    return Ok(None);
                };
                key
            }
            _ => return Ok(None),
        };
        let object = unwrap(member.object());
        let mut mutable = false;
        match object {
            Expression::Identifier(id) if id.name == "console" && self.symbol(id).is_none() => {
                return modules::builtins::console_method(key)
                    .map(|(name, intrinsic)| Some((name, intrinsic, true)))
                    .ok_or_else(|| CompileError {
                        span: member.span(),
                        message: format!("not supported yet: console.{key}"),
                    });
            }
            Expression::Identifier(id) => {
                mutable = matches!(
                    self.import_binding(id),
                    Some(LinkedBinding::BuiltinObject(_))
                );
            }
            Expression::CallExpression(call) => {
                if let Some(linked) = self.m.linked
                    && let Some(target) = linked.graph.require_target(linked.id, call.span)
                {
                    mutable = linked.graph.builtin(target);
                }
            }
            _ => {}
        }
        Ok(match self.module_member(object, key, member.span())? {
            Some(LinkedBinding::Intrinsic(_, name, intrinsic)) => Some((name, intrinsic, mutable)),
            _ => None,
        })
    }
}
