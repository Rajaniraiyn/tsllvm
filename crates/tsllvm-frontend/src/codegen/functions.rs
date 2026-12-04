//! Function emission: module globals, function bodies and closure values.

use super::*;

impl Module<'_, '_> {
    pub(super) fn emit_globals(&self, out: &mut String, flow: &mut ErrorFlow) {
        let mut globals: Vec<_> = self
            .bindings
            .iter()
            .filter_map(|(&sym, binding)| match binding {
                Binding::Global { name, lexical, .. }
                    if !self.is_realm_variable(sym) && !self.host_lexical(sym) =>
                {
                    Some((sym, name, *lexical))
                }
                _ => None,
            })
            .collect();
        globals.sort_unstable_by_key(|(sym, _, _)| sym.index());
        for (sym, name, lexical) in globals {
            let initial = if lexical { " {lexical}" } else { "" };
            self.locations.at(self.scoping.symbol_span(sym)).op(
                out,
                format_args!(
                    "{dyn_op_global} @{name}{initial}",
                    dyn_op_global = crate::dyn_ops::DynOp::Global
                ),
            );
            if !lexical && !self.closures.declarations.contains_key(&sym) {
                flow.seed(Flow::Global(name.clone()), Fact::Primitive);
            }
        }
    }

    /// Emits the program, or `None` when it may print a built-in Error but was
    /// emitted without the logical stack sites that Error's stack text needs.
    pub(super) fn emit(&self, program: &Program<'_>) -> Result<Option<String>> {
        let observes_realm = self.test262_host || observes_realm(program, self.scoping, |_| false);
        let mut out = String::new();
        let mut flow = ErrorFlow::new(self.arities().collect());
        if !self.test262_host
            && let Some(out) = self.emit_private_async_entry(program, &mut flow)?
        {
            return self.validated(flow, out);
        }
        self.emit_globals(&mut out, &mut flow);
        for idx in 0..self.fns.len() {
            out.push_str(&self.emit_fn(idx, program, &mut flow, observes_realm)?);
        }
        if self.test262_host {
            FunctionBuilder::new("tsjs_main").begin(&mut out);
            test262::emit_host_start(&mut out, &flow);
            out.push_str("    func.call @tsjs_test262_main() : () -> ()\n");
            FunctionBuilder::return_void(&mut out);
            FunctionBuilder::end(&mut out, None);
        }
        out.push_str(&flow.dynamic_functions);
        flow.regexps.emit(&mut out);
        self.validated(flow, out)
    }

    fn validated(&self, flow: ErrorFlow, out: String) -> Result<Option<String>> {
        let prints_errors = flow.validate().map_err(|(_, error)| error)?;
        Ok((self.tracks_stack_sites || !prints_errors).then_some(out))
    }

    pub(super) fn emit_fn(
        &self,
        idx: usize,
        program: &Program<'_>,
        flow: &mut ErrorFlow,
        observes_realm: bool,
    ) -> Result<String> {
        let info = &self.fns[idx];
        if idx != 0
            && flow.discard_function(
                self.function_base + idx,
                self.function_base + info.parent,
                info,
            )
        {
            return Ok(String::new());
        }
        let mut g = FnGen::new(self, idx, flow);
        let formals = info.node.params();
        let direct = (idx == 0)
            .then(|| self.eval_entry.as_ref()?.direct.as_ref())
            .flatten();
        g.observes_realm = observes_realm;
        let mut params = Vec::new();
        if let Some(formals) = formals {
            for p in &formals.items {
                if p.accessibility.is_some() || p.readonly || p.r#override {
                    return unsupported(p.span, "TypeScript constructor parameter properties");
                }
            }
            if patterns::simple_parameters(formals) {
                for p in &formals.items {
                    let BindingPattern::BindingIdentifier(id) = &p.pattern else {
                        unreachable!()
                    };
                    params.push((id.symbol_id.get().expect("semantic ran"), id.span));
                }
            }
        }
        let arg_count = formals.map_or(0, |p| p.items.len());
        let commonjs = self.is_commonjs();
        let direct_literal = self.is_direct_literal(idx);
        let takes_self = direct.is_none()
            && !direct_literal
            && (info.uses_self() || (commonjs && idx != 0) || self.tracks_function_identity(idx));
        g.takes_self = takes_self;
        let takes_new_target = direct.is_none() && self.passes_new_target(idx);
        let takes_receiver = self.passes_receiver(idx);
        let sloppy_receiver = takes_receiver && !self.is_strict(idx);
        let sloppy_wrapper = commonjs && idx == 0 && info.uses_this && !self.is_strict(idx);
        let mut signature = Vec::new();
        if let Some(direct) = direct {
            direct.signature(info, &mut signature);
            for (index, symbol) in direct.bindings.iter().enumerate() {
                g.locals.insert(*symbol, format!("%eval_slot{index}"));
            }
        }
        if takes_self {
            signature.push("%self: !dyn.value".into());
        }
        if direct_literal {
            signature.extend(
                info.captures
                    .iter()
                    .enumerate()
                    .map(|(i, &sym)| format!("%capture{i}: {}", self.capture_type(sym))),
            );
        }
        if takes_receiver {
            signature.push(
                if sloppy_receiver {
                    "%receiver_raw: !dyn.value"
                } else {
                    "%receiver: !dyn.value {dyn.realm_receiver}"
                }
                .into(),
            );
        }
        if commonjs && idx == 0 {
            signature.extend([
                "%wrapper: !dyn.value".into(),
                if sloppy_wrapper {
                    "%receiver_raw: !dyn.value"
                } else {
                    "%receiver: !dyn.value"
                }
                .into(),
            ]);
        }
        if takes_new_target {
            signature.push("%new_target: !dyn.value".into());
        }
        let field_initializer = matches!(info.node, FunctionNode::Field(_));
        if field_initializer {
            signature.push("%field_key: !dyn.value".into());
        }
        // Calls pass ordinary values after evaluating each argument's completion.
        signature.extend((0..arg_count).map(|i| format!("%arg{i}: !dyn.value {{dyn.ordinary}}")));
        if info.takes_argument_vector(self.scoping) {
            signature.extend(["%args: !dyn.args".into(), "%argc: i64".into()]);
        }
        let is_main = idx == 0 && self.linked.is_none() && self.eval_entry.is_none();
        let symbol = if is_main && self.test262_host {
            "tsjs_test262_main"
        } else {
            &info.symbol
        };
        let signature = signature.join(", ");
        let function = FunctionBuilder::new(symbol)
            .arguments(&signature)
            .returns((!is_main).then_some("!dyn.value"))
            .private(direct_literal)
            // A linked module body is called only by its generated loader.
            .closed(idx != 0 || (self.linked.is_some() && self.eval_entry.is_none()));

        let number_entry = g.emit_hinted_number_entry(&params);
        let drives_dispatcher = is_main
            && (self.has_dynamic_constructor
                || self.has_eval
                || async_functions::needs_dispatcher(program, self.scoping));
        if drives_dispatcher {
            g.line(dyn_op_name!(AsyncInstall).into());
            if let Some(entry) = self.entry_path {
                process::emit_entry(&mut g.body, entry);
            }
        }
        if (info.is_async() && !info.is_generator()) || self.async_module_body(idx) {
            g.async_start();
        }
        if sloppy_receiver || sloppy_wrapper {
            g.line(
                concat!(
                    "%receiver = ",
                    dyn_op_name!(SloppyReceiver),
                    " %receiver_raw"
                )
                .into(),
            );
        }
        if idx == 0 && direct.is_none() && info.class.new_target {
            g.line(concat!("%new_target = ", dyn_op_name!(Undefined)).into());
        }
        if idx == 0
            && !commonjs
            && info.uses_this
            && self
                .eval_entry
                .as_ref()
                .is_none_or(|entry| entry.direct.is_none())
        {
            let op = if program.source_type.is_commonjs() {
                dyn_op_name!(ObjectNew)
            } else if program.source_type.is_script() {
                dyn_op_name!(RealmGlobal)
            } else {
                dyn_op_name!(Undefined)
            };
            g.line(format!("%receiver = {op}"));
        }

        for (i, &sym) in info.captures.iter().enumerate() {
            let capture = if direct_literal {
                format!("%capture{i}")
            } else {
                g.op(g.capture_op(i, self.capture_type(sym)))
            };
            g.locals.insert(sym, capture);
        }
        if info.captures_this() {
            let i = info.captures.len();
            let (variable, ty) = if self.receiver_is_cell(idx) {
                ("%lexthis", "!dyn.ref")
            } else {
                ("%receiver", "!dyn.value")
            };
            g.line(format!("{variable} = {}", g.capture_op(i, ty)));
        }
        if commonjs && idx != 0 {
            let i = info.captures.len() + usize::from(info.captures_this());
            g.line(format!("%wrapper = {}", g.capture_op(i, "!dyn.value")));
        }
        if info.captures_arguments() {
            let i = info.captures.len() + usize::from(info.captures_this()) + usize::from(commonjs);
            g.arguments = Some(g.op(g.capture_op(i, "!dyn.ref")));
        }
        if let Some(sym) = info.self_name {
            g.locals.insert(sym, "%self".into());
            g.flow
                .seed(g.binding_flow(sym), Fact::Function(g.function_id(idx)));
        }

        g.emit_class_context();

        // Stack slots can be reused across block entries. Escaping lexical
        // bindings instead receive a fresh cell whenever their scope opens.
        let mut owned: Vec<_> = self
            .bindings
            .iter()
            .filter(|(_, b)| matches!(b, Binding::Local { owner, .. } if *owner == idx))
            .collect();
        owned.sort_by_key(|(sym, _)| sym.index());
        for (&sym, b) in owned {
            if g.locals.contains_key(&sym) {
                continue;
            }
            let Binding::Local { lexical, .. } = b else {
                unreachable!()
            };
            if !self.closures.cells.contains(&sym) {
                let slot = g.op(dyn_op_name!(Local).into());
                g.locals.insert(sym, slot);
            } else if !lexical {
                let u = if self.eval_variables.owned.contains(&sym) {
                    g.hole()
                } else {
                    g.undefined()
                };
                g.open_cell(sym, &u);
            }
            // With duplicate parameter names the last one wins.
            if let Some(i) = params.iter().rposition(|&(param, _)| param == sym) {
                let hint = g.hint_attr(params[i].1);
                let slot = &g.locals[&sym];
                g.line(format!(
                    "{dyn_op_store} %arg{i}, {slot}{hint}",
                    dyn_op_store = crate::dyn_ops::DynOp::Store
                ));
                g.flow
                    .connect(Flow::Argument(g.function_id(idx), i), g.binding_flow(sym));
            } else if commonjs
                && idx == 0
                && self.scoping.symbol_scope_id(sym) == self.scoping.root_scope_id()
                && graph::commonjs::PARAMS.contains(&self.scoping.symbol_name(sym))
            {
                let value = g.wrapper_get(self.scoping.symbol_name(sym));
                g.store_binding(sym, &value);
            } else if !lexical && !self.closures.declarations.contains_key(&sym) {
                g.flow.seed(g.binding_flow(sym), Fact::Primitive);
            }
        }

        if info.owns_arguments() {
            g.initialize_arguments(&params);
        }
        if let Some(formals) = formals.filter(|p| !patterns::simple_parameters(p)) {
            g.initialize_parameters(formals)?;
            for &sym in &info.separate_parameters {
                let value = g.load_binding(sym);
                g.open_cell(sym, &value);
            }
        }

        if info.is_generator() {
            g.generator_start();
        }
        match info.node {
            FunctionNode::Script if self.eval_entry.is_some() => g.eval_body(program)?,
            FunctionNode::Script if self.exposes_script_bindings() => {
                g.global_script_body(&program.body)?;
            }
            FunctionNode::Script if self.linked.is_some() && !self.script_goal => {
                g.linked_body(&program.body)?;
            }
            FunctionNode::Script => g.function_body(&program.body)?,
            FunctionNode::StaticBlock(block) => g.function_body(&block.body)?,
            FunctionNode::Field(field) => {
                let expression = field.value.as_ref().expect("initializer");
                let value = g.field_initializer(expression)?;
                g.complete(Completion::Return, Some(&value));
            }
            FunctionNode::Ordinary(f) => g.function_body(&f.body.as_ref().unwrap().statements)?,
            FunctionNode::Arrow(f) => match &f.body {
                ArrowFunctionBody::FunctionBody(b) => g.function_body(&b.statements)?,
                body => {
                    let v = g.returned_expr(body.to_expression())?;
                    g.complete(Completion::Return, Some(&v));
                }
            },
        }
        if !g.terminated {
            if is_main {
                if drives_dispatcher {
                    g.line(format!(
                        "{dyn_op_async_drain} {}",
                        program.source_type.is_module(),
                        dyn_op_async_drain = crate::dyn_ops::DynOp::AsyncDrain
                    ));
                }
                g.term("return".into());
            } else {
                let u = g.undefined();
                g.complete(Completion::Return, Some(&u));
            }
        }
        g.emit_exception_exit();
        let mut output = String::new();
        function.begin(&mut output);
        output.push_str(&g.body);
        FunctionBuilder::end(&mut output, Some(g.location()));
        if !direct_literal && self.has_closure_entry(idx) {
            let wrapper = format!("{}.entry", info.symbol);
            let entry = FunctionBuilder::closure(&wrapper).closed(true);
            entry.begin(&mut output);
            let mut args = Vec::new();
            if takes_self {
                args.push("%self".into());
            }
            if takes_receiver {
                args.push("%receiver".into());
            }
            if takes_new_target {
                args.push("%new_target".into());
            }
            if field_initializer {
                g.location().op(
                    &mut output,
                    concat!("    %field_key = ", dyn_op_name!(Arg), " %args, %argc, 0"),
                );
                args.push("%field_key".into());
            }
            for i in 0..arg_count {
                g.location().op(
                    &mut output,
                    format_args!(
                        "    %a{i} = {dyn_op_arg} %args, %argc, {i}",
                        dyn_op_arg = crate::dyn_ops::DynOp::Arg
                    ),
                );
                args.push(format!("%a{i}"));
            }
            let mut types = vec!["!dyn.value"; args.len()];
            if info.takes_argument_vector(self.scoping) {
                args.extend(["%args".into(), "%argc".into()]);
                types.extend(["!dyn.args", "i64"]);
            }
            let types = types.join(", ");
            let _ = writeln!(
                output,
                "    %r = func.call @{}({}) : ({types}) -> !dyn.value",
                info.symbol,
                args.join(", ")
            );
            entry.return_value(&mut output, "%r");
            FunctionBuilder::end(&mut output, Some(g.location()));
        }
        if let Some(number_entry) = number_entry {
            output.push_str(&number_entry);
        }
        Ok(output)
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn function_body(&mut self, stmts: &[Statement<'_>]) -> Result<()> {
        self.enter_lexicals(stmts);
        self.hoist_functions(stmts);
        self.emit_resource_scoped_statements(stmts)
    }

    pub(super) fn hoist_functions(&mut self, stmts: &[Statement<'_>]) {
        for s in stmts {
            let Some(function) = graph::modules::hoistable(s) else {
                continue;
            };
            if let Some(sym) = self.m.closures.declaration_symbol(function)
                && let Some(&target) = self.m.closures.declarations.get(&sym)
                && self.m.closures.materialized.contains(&target)
                && self.m.fns[target].node.span() == function.span
            {
                let v = self.make_closure(target, "");
                let storage = self
                    .m
                    .eval_entry
                    .as_ref()
                    .and_then(|entry| entry.direct.as_ref())
                    .and_then(|direct| direct.hoist_targets.get(&sym))
                    .copied()
                    .unwrap_or(sym);
                if let Some(name) = self.eval_global_name(storage) {
                    self.define_eval_global(&name, Some(&v));
                } else {
                    self.store_binding(storage, &v);
                }
            }
        }
    }

    pub(super) fn make_closure(&mut self, target: usize, inferred_name: &str) -> String {
        let f = &self.m.fns[target];
        let mut captures: Vec<_> = f
            .captures
            .iter()
            .map(|&sym| self.capture_operand(sym))
            .collect();
        let mut types: Vec<_> = f
            .captures
            .iter()
            .map(|&sym| self.m.capture_type(sym))
            .collect();
        if f.captures_this() {
            if self.m.receiver_is_cell(self.idx) {
                captures.push("%lexthis".into());
                types.push("!dyn.ref");
            } else {
                captures.push("%receiver".into());
                types.push("!dyn.value");
            }
        }
        if self.m.is_commonjs() {
            captures.push("%wrapper".into());
            types.push("!dyn.value");
        }
        if f.captures_arguments() {
            captures.push(self.arguments.clone().expect("parent arguments cell"));
            types.push("!dyn.ref");
        }
        if f.lexical_function() {
            for (used, value) in [
                (f.class.home, "%home"),
                (f.class.new_target, "%new_target"),
                (f.class.super_call, self.constructor_value()),
            ] {
                if used {
                    captures.push(value.into());
                    types.push("!dyn.value");
                }
            }
        }
        let name = if f.name.is_empty() {
            inferred_name
        } else {
            f.name
        };
        let span = f.method_source.unwrap_or_else(|| f.node.span());
        let source = &self.m.source.as_bytes()[span.start as usize..span.end as usize];
        let arity = f.length();
        let ordinary = matches!(f.node, FunctionNode::Ordinary(_))
            && !f.is_generator()
            && !f.is_async()
            && f.method_source.is_none();
        let spec = format!(
            "@{}.entry, {}, {}, {arity}, {ordinary} ({}) : ({}) -> !dyn.value",
            f.symbol,
            mlir_str(name.as_bytes()),
            mlir_str(source),
            captures.join(", "),
            types.join(", ")
        );
        self.emit_closure(f, self.function_id(target), &spec)
    }

    pub(super) fn emit_closure(
        &mut self,
        f: &FnInfo<'_>,
        function_id: usize,
        spec: &str,
    ) -> String {
        let value = self.op(format!(
            "{dyn_op_closure} {spec}",
            dyn_op_closure = crate::dyn_ops::DynOp::Closure
        ));
        let value = if f.is_generator() && f.is_async() {
            self.op(format!(
                "{dyn_op_async_generator_function} {value}",
                dyn_op_async_generator_function = crate::dyn_ops::DynOp::AsyncGeneratorFunction
            ))
        } else if f.is_generator() {
            self.op(format!(
                "{dyn_op_generator_function} {value}",
                dyn_op_generator_function = crate::dyn_ops::DynOp::GeneratorFunction
            ))
        } else if f.is_async() {
            self.op(format!(
                "{dyn_op_async_function} {value}",
                dyn_op_async_function = crate::dyn_ops::DynOp::AsyncFunction
            ))
        } else {
            value
        };
        self.flow
            .seed(self.value_flow(&value), Fact::Function(function_id));
        value
    }

    pub(super) fn named_expr(&mut self, e: &Expression<'_>, name: &str) -> Result<String> {
        self.with_span(e.span(), |g| g.named_expr_at(e, name))
    }

    fn named_expr_at(&mut self, e: &Expression<'_>, name: &str) -> Result<String> {
        match unwrap(e) {
            e @ (Expression::ArrowFunctionExpression(_) | Expression::FunctionExpression(_)) => {
                Ok(self.make_closure(self.m.closures.expressions[&e.span().start], name))
            }
            Expression::ClassExpression(class) => self.class_value(class, name),
            _ => self.expr(e),
        }
    }
}
