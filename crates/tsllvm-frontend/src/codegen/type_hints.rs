use oxc_ast::ast::Expression;
use oxc_span::{GetSpan, Span};

use super::{BinOp, FnGen, unwrap};
use crate::hints::Hint;

impl FnGen<'_, '_, '_> {
    pub(super) fn hint_attr(&self, span: Span) -> String {
        self.m.hints.get(span).map_or_else(String::new, |hint| {
            format!(" {{hint = #dyn.hint<{}>}}", hint.spelling())
        })
    }

    pub(super) fn hint_value(&mut self, value: String, span: Span) -> String {
        let attr = self.hint_attr(span);
        if attr.is_empty() {
            return value;
        }
        let hinted = self.op(format!(
            "{dyn_op_type_hint} {value}{attr}",
            dyn_op_type_hint = crate::dyn_ops::DynOp::TypeHint
        ));
        self.flow
            .connect(self.value_flow(&value), self.value_flow(&hinted));
        if let Some(&bound) = self.string_bounds.get(&value) {
            self.string_bounds.insert(hinted.clone(), bound);
        }
        hinted
    }

    pub(super) fn should_specialize_sub(
        &self,
        kind: BinOp,
        lhs: &Expression,
        rhs: &Expression,
    ) -> bool {
        let is_numeric = |operand: &Expression| {
            let operand = operand.without_parentheses();
            if matches!(
                operand,
                Expression::TSAsExpression(_) | Expression::TSTypeAssertion(_)
            ) && let Some(hint) = self.m.hints.get(operand.span())
            {
                return hint.is_numeric();
            }
            let inner = unwrap(operand);
            let span = inner.span();
            if matches!(
                inner,
                Expression::Identifier(_) | Expression::CallExpression(_)
            ) {
                self.m.hints.get(span).is_some_and(Hint::is_numeric)
            } else {
                self.m
                    .hints
                    .property(span)
                    .and_then(|hint| hint.value)
                    .or_else(|| Some(self.m.hints.element(span)?.value))
                    .is_some_and(Hint::is_numeric)
            }
        };
        kind == BinOp::Subtraction && is_numeric(lhs) && is_numeric(rhs)
    }

    pub(super) fn hinted_sub(&mut self, lhs: &str, rhs: &str) -> super::Result<String> {
        let numeric = self.op(format!(
            "{dyn_op_number_pair} {lhs}, {rhs}",
            dyn_op_number_pair = crate::dyn_ops::DynOp::NumberPair
        ));
        self.guarded_value(
            &numeric,
            |g| {
                let value = g.bounded(
                    format!(
                        "{dyn_op_number_sub} {lhs}, {rhs}",
                        dyn_op_number_sub = crate::dyn_ops::DynOp::NumberSub
                    ),
                    40,
                );
                g.flow.seed(g.value_flow(&value), super::Fact::Primitive);
                Ok(value)
            },
            |g| Ok(g.binary(BinOp::Subtraction, lhs, rhs)),
        )
    }
}
