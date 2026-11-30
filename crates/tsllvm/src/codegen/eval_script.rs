//! Ahead-of-time Script evaluation and its completion value.

use oxc_allocator::Allocator;
use oxc_ast_visit::{Visit, walk};
use oxc_span::SourceType;

use super::*;
use crate::intrinsic_registry::internal_intrinsic;

#[derive(Default)]
pub(super) struct EvalEntry {
    globals: Vec<(SymbolId, bool)>,
}

impl Module<'_, '_> {
    pub(super) fn references_eval(&self, program: &Program<'_>) -> bool {
        struct References(bool);

        impl<'a> Visit<'a> for References {
            fn visit_static_member_expression(&mut self, member: &StaticMemberExpression<'a>) {
                self.0 |= member.property.name == "eval";
                if !self.0 {
                    walk::walk_static_member_expression(self, member);
                }
            }

            fn visit_computed_member_expression(&mut self, member: &ComputedMemberExpression<'a>) {
                self.0 |= matches!(unwrap(&member.expression),
                    Expression::StringLiteral(key) if key.value == "eval");
                if !self.0 {
                    walk::walk_computed_member_expression(self, member);
                }
            }
        }

        let mut references = References(self.has_eval);
        if !references.0 {
            references.visit_program(program);
        }
        references.0
    }

    fn eval_reference(&self, expression: &Expression<'_>, depth: usize) -> bool {
        if depth >= 64 {
            return false;
        }
        let expression = unwrap(expression);
        match expression {
            Expression::Identifier(id) => {
                if let Some(initializer) = self.symbol(id).and_then(|s| self.initializers.get(&s)) {
                    return self.eval_reference(initializer, depth + 1);
                }
                self.unbound_name(expression) == Some("eval")
            }
            Expression::SequenceExpression(sequence) => sequence
                .expressions
                .last()
                .is_some_and(|last| self.eval_reference(last, depth + 1)),
            _ => static_eval::member_key(expression).is_some_and(|(base, key)| {
                key == "eval" && matches!(self.unbound_name(base), Some("globalThis" | "global"))
            }),
        }
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn resolves_realm_globals(&self) -> bool {
        self.m.has_eval || self.m.dynamic_scope.is_some()
    }

    pub(super) fn eval_global_name(&self, symbol: SymbolId) -> Option<String> {
        (self.m.eval_entry.is_some()
            && matches!(self.m.bindings.get(&symbol), Some(Binding::Global { .. })))
        .then(|| self.m.scoping.symbol_name(symbol).into())
    }

    pub(super) fn read_eval_global(&mut self, name: &str, allow_missing: bool) -> String {
        let value = self.realm_get(name, allow_missing);
        self.flow.connect(
            Flow::Property(name.as_bytes().into()),
            self.value_flow(&value),
        );
        value
    }

    pub(super) fn assign_eval_global(&mut self, name: &str, value: &str) {
        let key = self.string(name.as_bytes());
        let strict = self.bounded(format!("dyn.bool {}", self.strict()), 5);
        self.native_intrinsic_call(
            internal_intrinsic("eval_assign_global"),
            &[key, value.to_owned(), strict],
        );
        self.flow.connect(
            self.value_flow(value),
            Flow::Property(name.as_bytes().into()),
        );
    }

    pub(super) fn define_eval_global(&mut self, name: &str, value: &str) {
        let key = self.string(name.as_bytes());
        self.native_intrinsic_call(
            internal_intrinsic("eval_define_global"),
            &[key, value.to_owned()],
        );
        self.flow.connect(
            self.value_flow(value),
            Flow::Property(name.as_bytes().into()),
        );
    }

    pub(super) fn save_eval_result(&mut self, value: &str) {
        if let Some(slot) = self.eval_result.clone() {
            self.line(format!("dyn.store {value}, {slot}"));
            self.flow
                .connect(self.value_flow(value), self.value_flow(&slot));
        }
    }

    pub(super) fn load_eval_result(&mut self) -> Option<String> {
        let slot = self.eval_result.clone()?;
        let value = self.op(format!("dyn.load {slot}"));
        self.flow
            .connect(self.value_flow(&slot), self.value_flow(&value));
        Some(value)
    }

    pub(super) fn reset_eval_result(&mut self) {
        if self.eval_result.is_some() {
            let value = self.undefined();
            self.save_eval_result(&value);
        }
    }

    pub(super) fn eval_body(&mut self, program: &Program<'_>) -> Result<()> {
        self.eval_result = Some(self.op("dyn.local".into()));
        if let Some(directive) = program.directives.last() {
            let value = self.string(directive.expression.value.as_bytes());
            self.save_eval_result(&value);
        } else {
            self.reset_eval_result();
        }

        let entry = self.m.eval_entry.as_ref().unwrap();
        for &(symbol, function) in &entry.globals {
            let key = self.string(self.m.scoping.symbol_name(symbol).as_bytes());
            let function = self.bounded(format!("dyn.bool {function}"), 5);
            self.native_intrinsic_call(internal_intrinsic("eval_check_global"), &[key, function]);
        }
        self.enter_lexicals(&program.body);
        self.hoist_functions(&program.body);
        for &(symbol, function) in &entry.globals {
            if !function {
                let key = self.string(self.m.scoping.symbol_name(symbol).as_bytes());
                self.native_intrinsic_call(internal_intrinsic("eval_define_global"), &[key]);
            }
        }
        self.emit_stmts(&program.body)?;
        if !self.terminated {
            let value = self.load_eval_result().unwrap();
            self.complete(Completion::Return, Some(&value));
        }
        Ok(())
    }

    pub(super) fn call_eval(
        &mut self,
        call: &CallExpression<'_>,
        value: &str,
        receiver: &str,
        args: &[String],
    ) -> Result<Option<String>> {
        let Some(argument) = call.arguments.first().and_then(Argument::as_expression) else {
            return Ok(None);
        };
        if !self.m.eval_reference(&call.callee, 0) {
            return Ok(None);
        }
        let Some(Some(units)) = self.static_string(argument, 0) else {
            return Ok(None);
        };
        if matches!(unwrap(&call.callee), Expression::Identifier(id) if id.name == "eval") {
            return unsupported(call.span, "direct eval of statically known source");
        }
        let Ok(source) = String::from_utf16(&units) else {
            return unsupported(call.span, "eval source containing lone surrogates");
        };
        let original = self.native_intrinsic_call(internal_intrinsic("eval_original"), &[]);
        let same = self.binary("seq", value, &original);
        let same = self.truthy(&same);
        self.guarded_value(
            &same,
            |g| g.compile_eval_script(&source, call.span),
            |g| {
                let operands = args.join(", ");
                let label = g.callee_label(&call.callee);
                let result = g.op(format!(
                    "dyn.invoke {value}, {receiver}({operands}) {label}"
                ));
                g.check_call(&result, None, value, args, call.span);
                Ok(result)
            },
        )
        .map(Some)
    }

    fn compile_eval_script(&mut self, source: &str, span: Span) -> Result<String> {
        let allocator = Allocator::default();
        let parsed = crate::parse_as(&allocator, source, SourceType::script());
        if let Some(diagnostic) = parsed.diagnostics.first() {
            let token = diagnostic.labels.first().map_or(Span::default(), |label| {
                Span::new(label.offset(), label.offset() + label.len())
            });
            return self.eval_syntax_error(&diagnostic.to_string(), source, token, span);
        }
        let semantic = crate::analyze(&parsed);
        if let Some(diagnostic) = semantic.diagnostics.first() {
            let token = diagnostic.labels.first().map_or(Span::default(), |label| {
                Span::new(label.offset(), label.offset() + label.len())
            });
            return self.eval_syntax_error(&diagnostic.to_string(), source, token, span);
        }
        let scoping = semantic.semantic.scoping();
        let legacy = annex_b::prepare(&parsed.program, scoping);
        let site = self.flow.dynamic_site.unwrap_or(span);
        let scope = self.m.dynamic_scope();
        let mut module =
            closures::analyze_program(&parsed.program, scoping, None, legacy.as_ref(), true)
                .map_err(|error| CompileError {
                    span: site,
                    ..error
                })?;
        let mut globals: Vec<_> = module
            .bindings
            .iter()
            .filter_map(|(&sym, binding)| {
                matches!(binding, Binding::Global { .. })
                    .then_some((sym, module.closures.declarations.contains_key(&sym)))
            })
            .collect();
        globals.sort_unstable_by_key(|&(sym, function)| (!function, sym.index()));
        for &(sym, _) in &globals {
            let name = module.scoping.symbol_name(sym);
            if let Some(binding) = scope.globals.get(name) {
                if !binding.lexical {
                    return unsupported(
                        span,
                        "eval redeclaration of an existing Script var binding",
                    );
                }
                self.throw_error(
                    "SyntaxError",
                    &format!("Identifier '{name}' has already been declared"),
                );
                return Ok(self.undefined());
            }
        }
        module.eval_entry = Some(EvalEntry { globals });
        module.dynamic_scope = Some(scope);
        module.script_goal = false;
        module.function_base = self.flow.add_functions(module.arities());
        for info in &mut module.fns {
            info.symbol = format!("tsjs_eval.{}.{}", module.function_base, info.symbol);
        }
        let previous = self.flow.dynamic_site.replace(site);
        let emitted = (0..module.fns.len()).try_for_each(|idx| {
            let ir = module.emit_fn(idx, &parsed.program, self.flow, true)?;
            self.flow.dynamic_functions.push_str(&ir);
            Ok::<_, CompileError>(())
        });
        self.flow.dynamic_site = previous;
        emitted.map_err(|error| CompileError {
            span: site,
            ..error
        })?;

        let symbol = &module.fns[0].symbol;
        let value = self.op(format!("func.call @{symbol}() : () -> !dyn.value"));
        self.check_call(&value, Some(module.function_base), "", &[], span);
        Ok(value)
    }

    fn eval_syntax_error(
        &mut self,
        diagnostic: &str,
        source: &str,
        token: Span,
        span: Span,
    ) -> Result<String> {
        let Some(message) = static_eval::syntax_message(
            diagnostic,
            source,
            token,
            static_eval::SyntaxContext::Eval,
        ) else {
            return unsupported(span, &format!("eval syntax diagnostic: {diagnostic}"));
        };
        self.throw_error("SyntaxError", &message);
        Ok(self.undefined())
    }
}
