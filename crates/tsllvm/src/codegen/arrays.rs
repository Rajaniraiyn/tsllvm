use super::*;

const ARRAY_REGISTRY: &str = include_str!("../../../../runtime/tsllvm_array_intrinsics.def");

pub(super) fn array_intrinsic(name: &[u8]) -> Option<usize> {
    ARRAY_REGISTRY
        .lines()
        .filter_map(|line| line.strip_prefix("ARRAY_METHOD("))
        .position(|entry| {
            entry
                .split(", ")
                .nth(1)
                .is_some_and(|method| method.as_bytes() == name)
        })
}

impl FnGen<'_, '_, '_> {
    pub(super) fn array_constructor(&mut self) -> String {
        let constructor = self.op("dyn.array.constructor".into());
        self.flow
            .seed(self.value_flow(&constructor), Fact::ArrayConstructor);
        constructor
    }

    pub(super) fn array_literal(&mut self, literal: &ArrayExpression<'_>) -> Result<String> {
        let array = self.op("dyn.array.new".into());
        self.flow.new_object(self.value_flow(&array));
        self.flow.seed(self.value_flow(&array), Fact::Array);
        for element in &literal.elements {
            match element {
                ArrayExpressionElement::Elision(_) => {
                    self.checked_object_op(format!("dyn.array.elide {array}"));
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
                    self.checked_object_op(format!("dyn.array.spread {array}, {value}, {message}"));
                }
                element => {
                    let value = self.expr(element.to_expression())?;
                    self.flow
                        .write_array_element(self.value_flow(&array), self.value_flow(&value));
                    self.checked_object_op(format!("dyn.array.append {array}, {value}"));
                }
            }
        }
        Ok(array)
    }
}
