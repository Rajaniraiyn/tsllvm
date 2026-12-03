use super::*;

impl Module<'_, '_> {
    pub(super) fn is_direct_literal(&self, target: usize) -> bool {
        let info = &self.fns[target];
        target != 0
            && !info.declaration
            && self.closures.immediate.contains(&info.node.span().start)
            && !self.is_commonjs()
            && !info.needs_function_object()
            && !info.takes_argument_vector(self.scoping)
            && !info.is_async()
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn direct_call(
        &mut self,
        call: &CallExpression<'_>,
        callee: &Expression<'_>,
    ) -> Result<Option<String>> {
        let (target, mut operands, mut types) = match callee {
            Expression::Identifier(id) if !self.has_eval_reference(id) => {
                let Some((symbol, target)) = self
                    .symbol(id)
                    .and_then(|sym| self.direct_declaration(sym).map(|target| (sym, target)))
                else {
                    return Ok(None);
                };
                let info = &self.m.fns[target];
                let environment = if info.captures.is_empty()
                    && !self.m.is_commonjs()
                    && !self.m.tracks_function_identity(target)
                {
                    None
                } else if target == self.idx {
                    Some("%self".into())
                } else {
                    Some(self.load_binding(symbol))
                };
                let types = vec!["!dyn.value"; usize::from(environment.is_some())];
                (target, environment.into_iter().collect::<Vec<_>>(), types)
            }
            Expression::ArrowFunctionExpression(_) | Expression::FunctionExpression(_) => {
                let target = self.m.closures.expressions[&callee.span().start];
                if !self.m.is_direct_literal(target) {
                    return Ok(None);
                }
                let info = &self.m.fns[target];
                let captures = info.captures.iter().map(|&sym| self.capture_operand(sym));
                let operands = captures.collect();
                let types = info.captures.iter().map(|&sym| self.m.capture_type(sym));
                (target, operands, types.collect())
            }
            _ => return Ok(None),
        };

        let info = &self.m.fns[target];
        let mut args = self.call_arguments(&call.arguments)?;
        args.resize_with(info.node.params().unwrap().items.len(), || self.undefined());
        if self.m.passes_receiver(target) {
            operands.push(self.undefined());
            types.push("!dyn.value");
        }
        if self.m.passes_new_target(target) {
            operands.push(self.undefined());
            types.push("!dyn.value");
        }
        operands.extend(args.iter().cloned());
        types.resize(operands.len(), "!dyn.value");

        let types = types.join(", ");
        let text = format!(
            "func.call @{}({}) : ({types}) -> !dyn.value",
            info.symbol,
            operands.join(", ")
        );
        let result = if self.m.tracks_stack_sites && self.m.stack_transparent(target) {
            self.op(text)
        } else {
            self.scoped_call(text, callee, call.span, false)
        };
        self.check_call(
            &result,
            Some(self.function_id(target)),
            "",
            Some(&args),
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
