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
        let mut module = closures::analyze(program, scoping, Some(linked))?;
        module.hints = hints;
        self.flow.module = linked.id;
        module.function_base = self
            .flow
            .add_functions(module.arities().chain(std::iter::once(0)));
        module.emit_linked(program, &mut self.flow)
    }

    pub(crate) fn finish(
        self,
        out: &mut String,
        order: &[ModuleId],
    ) -> std::result::Result<(), (ModuleId, CompileError)> {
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
        if commonjs {
            let _ = writeln!(out, "dyn.global @{}", modules::commonjs_exports(linked.id));
        }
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
        emit_loader(&mut out, linked);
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
        if linked.graph.cjs_replaces_exports(linked.id) {
            flow.connect(
                Flow::Global(modules::commonjs_exports(linked.id)),
                Flow::Global(default),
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
    let commonjs = linked.graph.is_commonjs(id);
    let _ = writeln!(out, "dyn.global @mod{id}.started");
    if !commonjs {
        let _ = writeln!(out, "dyn.global @mod{id}.failed\ndyn.global @mod{id}.error");
    }
    let _ = writeln!(out, "func.func @mod{id}.load() -> !dyn.value {{");
    let _ = writeln!(
        out,
        "    %started = dyn.global_ref @mod{id}.started\n    %status = dyn.load %started\n    %seen = dyn.truthy %status"
    );
    if commonjs {
        out.push_str("    cf.cond_br %seen, ^done, ^start\n");
    } else {
        let _ = writeln!(out, "    %failed = dyn.global_ref @mod{id}.failed");
        out.push_str("    cf.cond_br %seen, ^cached, ^start\n");
    }
    out.push_str("  ^start:\n    %yes = dyn.bool true\n    dyn.store %yes, %started\n");
    for (index, dependency) in linked.graph.dependencies(id).enumerate() {
        let thunk = if linked.graph.cjs_replaces_exports(dependency) {
            "import"
        } else {
            "load"
        };
        let _ = writeln!(
            out,
            "    %dependency{index} = func.call @mod{dependency}.{thunk}() : () -> !dyn.value\n    %depError{index} = dyn.is_exception %dependency{index}\n    cf.cond_br %depError{index}, ^error, ^next{index}\n  ^next{index}:"
        );
    }
    let _ = writeln!(
        out,
        "    %result = func.call @mod{id}.eval() : () -> !dyn.value\n    %bodyError = dyn.is_exception %result\n    cf.cond_br %bodyError, ^error, ^done"
    );
    out.push_str("  ^error:\n");
    if commonjs {
        out.push_str("    %no = dyn.bool false\n    dyn.store %no, %started\n");
    } else {
        let _ = writeln!(out, "    %errorSlot = dyn.global_ref @mod{id}.error");
        out.push_str("    %error = dyn.take_exception\n    dyn.store %error, %errorSlot\n    dyn.store %yes, %failed\n    dyn.raise %error\n");
    }
    out.push_str("    %token = dyn.exception_token\n    return %token : !dyn.value\n");
    if !commonjs {
        out.push_str("  ^cached:\n    %failure = dyn.load %failed\n    %hasError = dyn.truthy %failure\n    cf.cond_br %hasError, ^rethrow, ^done\n  ^rethrow:\n");
        let _ = writeln!(
            out,
            "    %saved = dyn.global_ref @mod{id}.error\n    %thrown = dyn.load %saved\n    dyn.raise %thrown"
        );
        out.push_str(
            "    %cachedToken = dyn.exception_token\n    return %cachedToken : !dyn.value\n",
        );
    }
    out.push_str(
        "  ^done:\n    %undefined = dyn.undefined\n    return %undefined : !dyn.value\n}\n",
    );
    if linked.graph.cjs_replaces_exports(id) {
        emit_commonjs_import(out, id);
    }
}

fn emit_commonjs_import(out: &mut String, id: ModuleId) {
    let slot = modules::commonjs_exports(id);
    let default = modules::default_name(id);
    let _ = writeln!(out, "dyn.global @{default}\ndyn.global @mod{id}.imported");
    let _ = writeln!(out, "func.func @mod{id}.import() -> !dyn.value {{");
    let _ = writeln!(
        out,
        "    %seen = dyn.global_ref @mod{id}.imported\n    %status = dyn.load %seen"
    );
    out.push_str("    %done = dyn.truthy %status\n    cf.cond_br %done, ^done, ^load\n  ^load:\n");
    let _ = writeln!(
        out,
        "    %result = func.call @mod{id}.load() : () -> !dyn.value\n    %failed = dyn.is_exception %result\n    cf.cond_br %failed, ^error, ^save\n  ^save:"
    );
    let _ = writeln!(
        out,
        "    %exports = dyn.global_ref @{slot}\n    %current = dyn.load %exports\n    %default = dyn.global_ref @{default}\n    dyn.store %current, %default"
    );
    out.push_str("    %yes = dyn.bool true\n    dyn.store %yes, %seen\n    cf.br ^done\n  ^done:\n    %undefined = dyn.undefined\n    return %undefined : !dyn.value\n  ^error:\n    return %result : !dyn.value\n}\n");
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
        if self.is_commonjs() {
            self.function_body(stmts)
        } else {
            self.emit_stmts(stmts)
        }
    }

    pub(super) fn is_commonjs(&self) -> bool {
        self.m
            .linked
            .is_some_and(|linked| linked.graph.is_commonjs(linked.id))
    }

    pub(super) fn module_this(&mut self, span: Span) -> Result<String> {
        let mut owner = self.idx;
        while matches!(self.m.fns[owner].node, FunctionNode::Arrow(_)) {
            owner = self.m.fns[owner].parent;
        }
        if owner == 0 && self.m.linked.is_some() {
            if self.is_commonjs() {
                return unsupported(span, "CommonJS wrapper `this` as an object");
            }
            return Ok(self.undefined());
        }
        unsupported(span, "`this`")
    }

    pub(super) fn commonjs_location(&self, name: &str) -> Option<&'s str> {
        let linked = self.m.linked.filter(|m| m.graph.is_commonjs(m.id))?;
        let property = match name {
            "__filename" => "filename",
            "__dirname" => "dirname",
            _ => return None,
        };
        linked.graph.metadata(linked.id, property)
    }

    pub(super) fn assign_commonjs_exports(
        &mut self,
        a: &AssignmentExpression<'_>,
    ) -> Result<Option<String>> {
        if !self.is_commonjs()
            || !matches!(&a.left, AssignmentTarget::StaticMemberExpression(m) if crate::modules::commonjs::is_exports(m, self.m.scoping))
        {
            return Ok(None);
        }
        if a.operator != AssignmentOperator::Assign {
            return unsupported(
                a.span,
                "reading or updating CommonJS module.exports before object lowering",
            );
        }
        let value = self.expr(&a.right)?;
        self.store_global(&modules::commonjs_exports(self.module_id()), &value);
        Ok(Some(value))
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
        self.load_required_module(target);
        if !need_value {
            return Ok(Some(self.undefined()));
        }
        let binding = linked.graph.require_value(linked.id, target, c.span)?;
        self.read_module_binding(&binding, c.span).map(Some)
    }

    fn load_required_module(&mut self, target: ModuleId) {
        let linked = self.m.linked.expect("linked require");
        if !linked.graph.builtin(target) {
            let result = self.op(format!("func.call @mod{target}.load() : () -> !dyn.value"));
            // The loader can propagate arbitrary values thrown by the graph.
            self.check_module_exception(&result, target);
        }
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
                Declaration::FunctionDeclaration(_)
                | Declaration::TSInterfaceDeclaration(_)
                | Declaration::TSTypeAliasDeclaration(_) => Ok(()),
                _ => unsupported(d.span, "this export declaration"),
            },
            Statement::ExportDefaultDeclaration(d) if d.declaration.is_expression() => {
                let value = self.named_expr(d.declaration.to_expression(), "default")?;
                self.store_global(&modules::default_name(linked.id), &value);
                Ok(())
            }
            _ => Ok(()),
        }
    }

    fn store_global(&mut self, name: &str, value: &str) {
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
            LinkedBinding::Namespace(_) => {
                unsupported(span, "module namespace escaping as a value")
            }
            LinkedBinding::BuiltinObject(_) => {
                unsupported(span, "built-in module object escaping as a value")
            }
            LinkedBinding::Intrinsic(_, name, intrinsic) => {
                Ok(self.intrinsic_value(name, *intrinsic))
            }
        }
    }

    pub(super) fn linked_member(
        &mut self,
        member: &MemberExpression<'_>,
    ) -> Result<Option<String>> {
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
        {
            self.load_required_module(target);
            if linked.graph.builtin(target) {
                let binding = linked.graph.builtin_member(target, property, span)?;
                return self.read_module_binding(&binding, span).map(Some);
            }
            if linked
                .graph
                .member(target, "module.exports", span)?
                .is_none()
            {
                return match linked.graph.member(target, property, span)? {
                    Some(binding) => self.read_module_binding(&binding, span).map(Some),
                    None => Ok(Some(self.undefined())),
                };
            }
        }
        if let Expression::Identifier(id) = object
            && id.name == "console"
            && self.symbol(id).is_none()
        {
            let (name, intrinsic) =
                modules::builtins::console_method(property).ok_or_else(|| CompileError {
                    span,
                    message: format!("not supported yet: console.{property}"),
                })?;
            return Ok(Some(self.intrinsic_value(name, intrinsic)));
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

    pub(super) fn intrinsic_callee(&self, callee: &Expression<'_>) -> Result<Option<Intrinsic>> {
        let binding = match callee {
            Expression::Identifier(id) => self.import_binding(id).cloned(),
            Expression::StaticMemberExpression(m) if !m.optional => {
                let property = m.property.name.as_str();
                if let Expression::Identifier(obj) = unwrap(&m.object)
                    && obj.name == "console"
                    && self.symbol(obj).is_none()
                {
                    return modules::builtins::console_method(property)
                        .map(|(_, intrinsic)| Some(intrinsic))
                        .ok_or_else(|| CompileError {
                            span: m.span,
                            message: format!("not supported yet: console.{property}"),
                        });
                }
                self.module_member(&m.object, property, m.span)?
            }
            Expression::ComputedMemberExpression(m) if !m.optional => match unwrap(&m.expression) {
                Expression::StringLiteral(key) if let Some(name) = key.value.as_str() => {
                    self.module_member(&m.object, name, m.span)?
                }
                _ => None,
            },
            _ => None,
        };
        Ok(match binding {
            Some(LinkedBinding::Intrinsic(_, _, intrinsic)) => Some(intrinsic),
            _ => None,
        })
    }
}
