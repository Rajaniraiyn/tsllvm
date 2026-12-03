use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn array_constructor(&mut self) -> String {
        let constructor = self.op(dyn_op_name!(ArrayConstructor).into());
        self.flow
            .seed(self.value_flow(&constructor), Fact::ArrayConstructor);
        constructor
    }

    pub(super) fn array_literal(&mut self, literal: &ArrayExpression<'_>) -> Result<String> {
        let array = self.op(dyn_op_name!(ArrayNew).into());
        self.flow.new_object(self.value_flow(&array));
        self.flow.seed(self.value_flow(&array), Fact::Array);
        for element in &literal.elements {
            match element {
                ArrayExpressionElement::Elision(_) => {
                    self.checked_object_op(format!(
                        "{dyn_op_array_elide} {array}",
                        dyn_op_array_elide = crate::dyn_ops::DynOp::ArrayElide
                    ));
                }
                ArrayExpressionElement::SpreadElement(spread) => {
                    let value = self.expr(&spread.argument)?;
                    let operand = unwrap(&spread.argument);
                    let (reference, suffix) = match operand {
                        Expression::CallExpression(call) => (
                            unwrap(&call.callee),
                            " is not a function or its return value is not iterable",
                        ),
                        _ => (operand, " is not iterable"),
                    };
                    let span = reference.span();
                    let mut message =
                        self.m.source.as_bytes()[span.start as usize..span.end as usize].to_vec();
                    message.extend_from_slice(suffix.as_bytes());
                    let message = mlir_str(&message);
                    self.checked_object_op(format!(
                        "{dyn_op_array_spread} {array}, {value}, {message}",
                        dyn_op_array_spread = crate::dyn_ops::DynOp::ArraySpread
                    ));
                }
                element => {
                    let value = self.expr(element.to_expression())?;
                    self.flow
                        .write_array_element(self.value_flow(&array), self.value_flow(&value));
                    self.checked_object_op(format!(
                        "{dyn_op_array_append} {array}, {value}",
                        dyn_op_array_append = crate::dyn_ops::DynOp::ArrayAppend
                    ));
                }
            }
        }
        Ok(array)
    }
}
