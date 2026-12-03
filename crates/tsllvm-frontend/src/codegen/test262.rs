//! Discover statically known source for the opt-in Test262 Script evaluator.
use oxc_ast_visit::{Visit, walk};

use super::*;
use crate::intrinsic_registry::internal_intrinsic;

impl Module<'_, '_> {
    fn test262_host_reference(&self, value: &Expression<'_>, depth: usize) -> bool {
        if depth >= 32 {
            return false;
        }
        match unwrap(value) {
            Expression::Identifier(id) => self.symbol(id).map_or(id.name == "$262", |symbol| {
                self.initializers
                    .get(&symbol)
                    .and_then(dynamic_function::calls::Initializer::expression)
                    .is_some_and(|source| self.test262_host_reference(source, depth + 1))
            }),
            Expression::CallExpression(call) => dynamic_function::member_key(&call.callee)
                .is_some_and(|(base, key)| {
                    key == "createRealm" && self.test262_host_reference(base, depth + 1)
                }),
            expression => dynamic_function::member_key(expression).is_some_and(|(base, key)| {
                key == "$262" && self.unbound_name(base) == Some("globalThis")
            }),
        }
    }

    fn test262_eval_reference(&self, value: &Expression<'_>, depth: usize) -> bool {
        if depth >= 32 {
            return false;
        }
        if let Expression::Identifier(id) = unwrap(value) {
            return self
                .symbol(id)
                .and_then(|symbol| self.initializers.get(&symbol))
                .is_some_and(|source| match source {
                    dynamic_function::calls::Initializer::Expression(source) => {
                        self.test262_eval_reference(source, depth + 1)
                    }
                    dynamic_function::calls::Initializer::Property(base, "evalScript") => {
                        self.test262_host_reference(base, depth + 1)
                    }
                    _ => false,
                });
        }
        dynamic_function::member_key(value).is_some_and(|(base, key)| {
            key == "evalScript" && self.test262_host_reference(base, depth + 1)
        })
    }

    pub(super) fn uses_test262_eval(&self, program: &Program<'_>) -> bool {
        struct UsesEval<'m, 'a, 's> {
            module: &'m Module<'a, 's>,
            found: bool,
        }

        impl<'a> Visit<'a> for UsesEval<'_, 'a, '_> {
            fn visit_call_expression(&mut self, call: &CallExpression<'a>) {
                self.found |= self.module.test262_eval_reference(&call.callee, 0);
                if !self.found {
                    walk::walk_call_expression(self, call);
                }
            }
        }

        if !self.script_goal {
            return false;
        }
        let mut visitor = UsesEval {
            module: self,
            found: false,
        };
        visitor.visit_program(program);
        visitor.found
    }

    pub(super) fn host_script(&self) -> bool {
        self.eval_entry
            .as_ref()
            .is_some_and(|entry| entry.host_script)
            || self.test262_script_globals
    }

    pub(super) fn host_lexical(&self, symbol: SymbolId) -> bool {
        self.host_script()
            && matches!(
                self.bindings.get(&symbol),
                Some(Binding::Global { lexical: true, .. })
            )
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn register_test262_script(&mut self, call: &CallExpression<'_>) -> Result<()> {
        if !self.m.test262_host || !self.m.test262_eval_reference(&call.callee, 0) {
            return Ok(());
        }
        let source = call
            .arguments
            .first()
            .and_then(Argument::as_expression)
            .and_then(|arg| self.m.string_candidate(arg, 0).flatten())
            .ok_or_else(|| CompileError {
                span: call.span,
                message: "not supported yet: unbounded $262.evalScript source".into(),
            })?;
        let Ok(source) = String::from_utf16(&source) else {
            return unsupported(
                call.span,
                "$262.evalScript source containing lone surrogates",
            );
        };
        if self.flow.test262_scripts.contains_key(&source) {
            return Ok(());
        }

        let id = self.flow.add_functions(std::iter::once(0));
        let symbol = format!("tsjs_test262_script.{id}");
        self.flow
            .test262_scripts
            .insert(source.clone(), symbol.clone());
        let mut thunk = FnGen::new(self.m, self.idx, self.flow);
        thunk.body_id = id;
        let value = thunk.compile_script_source(&source, call.span, None, true)?;
        if !thunk.terminated {
            thunk.term(format!("return {value} : !dyn.value"));
        }
        if let Some(exit) = thunk.exception_exit.take() {
            thunk.start(&exit);
            thunk.term(dyn_op_name!(ReturnException).into());
        }
        FunctionBuilder::dyn_value(&symbol).write(&mut thunk.flow.dynamic_functions, &thunk.body);
        Ok(())
    }

    pub(super) fn store_host_lexical(&mut self, symbol: SymbolId, value: &str) {
        let key = self.string(self.m.scoping.symbol_name(symbol).as_bytes());
        self.native_intrinsic_call(
            internal_intrinsic("script_write_lexical"),
            &[key, value.into()],
        );
    }
}

pub(super) fn emit_host_start(out: &mut String, flow: &ErrorFlow) {
    out.push_str(concat!("    ", dyn_op_name!(Test262Install), "\n"));
    for (source, symbol) in &flow.test262_scripts {
        let _ = writeln!(
            out,
            "    {dyn_op_test262_script} {}, @{symbol}",
            mlir_str(source.as_bytes()),
            dyn_op_test262_script = crate::dyn_ops::DynOp::Test262Script
        );
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn evaluates_compiled_scripts_through_the_host_entry() {
        let source = include_str!("../../../../tests/e2e/test262-host/eval-script.mjs");
        let arena = oxc_allocator::Allocator::default();
        let parsed = crate::parse::parse_as(&arena, source, oxc_span::SourceType::mjs());
        let semantic = crate::parse::analyze(&parsed);
        let options = EmitOptions {
            hints: Hints::Off,
            path: std::path::Path::new("<input>"),
            test262_host: true,
            commonjs_path: None,
            entry_path: None,
        };
        let mlir = emit_module(&parsed.program, semantic.semantic.scoping(), options)
            .expect("compile the Test262 host fixture");
        assert!(mlir.contains(concat!(
            dyn_op_name!(Test262Script),
            " \"count\", @tsjs_test262_script."
        )));
        assert!(mlir.contains(concat!(
            dyn_op_name!(Test262Script),
            " \"this\", @tsjs_test262_script."
        )));
    }
}
