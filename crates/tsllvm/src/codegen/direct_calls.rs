use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn direct_call(
        &mut self,
        call: &CallExpression<'_>,
        callee: &Expression<'_>,
    ) -> Result<Option<String>> {
        let (target, environment) = match callee {
            Expression::Identifier(id) if !self.has_eval_reference(id) => {
                let Some((symbol, target)) = self
                    .symbol(id)
                    .and_then(|sym| self.direct_declaration(sym).map(|target| (sym, target)))
                else {
                    return Ok(None);
                };
                let info = &self.m.fns[target];
                let environment = if info.captures.is_empty() && !self.m.is_commonjs() {
                    None
                } else if target == self.idx {
                    Some("%self".into())
                } else {
                    Some(self.load_binding(symbol))
                };
                (target, environment)
            }
            Expression::ArrowFunctionExpression(_) | Expression::FunctionExpression(_)
                if !self.m.is_commonjs() =>
            {
                let target = self.m.closures.expressions[&callee.span().start];
                let info = &self.m.fns[target];
                // The callee value is consumed here. Its body can bypass the
                // object only if it requires neither identity nor an environment.
                if info.uses_self() || info.takes_argument_vector(self.m.scoping) || info.is_async()
                {
                    return Ok(None);
                }
                (target, None)
            }
            _ => return Ok(None),
        };

        let info = &self.m.fns[target];
        let mut args = self.call_arguments(&call.arguments)?;
        args.resize_with(info.node.params().unwrap().items.len(), || self.undefined());
        let mut operands: Vec<_> = environment.into_iter().collect();
        if info.takes_receiver() {
            operands.push(self.undefined());
        }
        if info.class.new_target {
            operands.push(self.undefined());
        }
        operands.extend(args.iter().cloned());

        let types = vec!["!dyn.value"; operands.len()].join(", ");
        let result = self.op(format!(
            "func.call @{}({}) : ({types}) -> !dyn.value",
            info.symbol,
            operands.join(", ")
        ));
        self.check_call(
            &result,
            Some(self.function_id(target)),
            "",
            &args,
            call.span,
        );
        Ok(Some(result))
    }

    pub(super) fn direct_declaration(&self, sym: SymbolId) -> Option<usize> {
        if (self.m.exposes_script_bindings() || self.m.eval_entry.is_some())
            && matches!(self.m.bindings.get(&sym), Some(Binding::Global { .. }))
        {
            return None;
        }
        self.m
            .closures
            .declarations
            .get(&sym)
            .copied()
            .filter(|target| {
                !self.m.fns[*target].block_declaration
                    && !self.m.fns[*target].takes_argument_vector(self.m.scoping)
                    && !self.m.fns[*target].is_generator()
            })
            .filter(|_| !self.m.closures.var_initializers.contains(&sym))
            .filter(|_| !self.m.scoping.symbol_is_mutated(sym))
    }
}
