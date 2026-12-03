use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn bigint_literal(&mut self, literal: &BigIntLiteral<'_>) -> String {
        self.bigint_decimal(literal.value.as_str())
    }

    pub(super) fn bigint_decimal(&mut self, decimal: &str) -> String {
        let value = self.op(format!(
            "{dyn_op_big_int} {}",
            mlir_str(decimal.as_bytes()),
            dyn_op_big_int = crate::dyn_ops::DynOp::BigInt
        ));
        self.flow.seed(self.value_flow(&value), Fact::BigInt);
        if decimal.len() > 15 {
            self.check_builtin_exception(&value);
        }
        value
    }

    pub(super) fn numeric_update(&mut self, operator: UpdateOperator, value: &str) -> String {
        let kind = match operator {
            UpdateOperator::Increment => UnOp::Increment,
            UpdateOperator::Decrement => UnOp::Decrement,
        };
        self.unary(kind, value)
    }

    pub(super) fn propagate_bigint(&mut self, operand: &str, result: &str) {
        self.propagate_bigint_as(operand, result, Fact::BigInt);
    }

    pub(super) fn propagate_boxed_bigint(&mut self, operand: &str, result: &str) {
        self.propagate_bigint_as(operand, result, Fact::BoxedBigInt);
    }

    fn propagate_bigint_as(&mut self, operand: &str, result: &str, fact: Fact) {
        let result = self.value_flow(result);
        self.flow
            .bigint_edges
            .entry(self.value_flow(operand))
            .or_default()
            .push((result, fact));
    }
}
