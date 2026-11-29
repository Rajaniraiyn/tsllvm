use oxc_ast::ast::Expression;
use oxc_span::{GetSpan, Span};

use super::{FnGen, unwrap};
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
        let hinted = self.op(format!("dyn.type_hint {value}{attr}"));
        self.flow
            .connect(self.value_flow(&value), self.value_flow(&hinted));
        if let Some(&bound) = self.string_bounds.get(&value) {
            self.string_bounds.insert(hinted.clone(), bound);
        }
        hinted
    }

    pub(super) fn binary_hint(
        &self,
        kind: &str,
        lhs: &Expression,
        rhs: &Expression,
    ) -> &'static str {
        let is_numeric = |operand| {
            let operand = unwrap(operand);
            matches!(
                operand,
                Expression::Identifier(_) | Expression::CallExpression(_)
            ) && self
                .m
                .hints
                .get(operand.span())
                .is_some_and(Hint::is_numeric)
        };
        if kind == "sub" && is_numeric(lhs) && is_numeric(rhs) {
            " {hint = #dyn.hint<number>}"
        } else {
            ""
        }
    }
}
