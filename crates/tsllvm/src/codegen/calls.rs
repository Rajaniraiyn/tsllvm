use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn checked_value_call(
        &mut self,
        expression: &Expression<'_>,
        callee: &str,
        receiver: Option<&str>,
        args: &[String],
        span: Span,
    ) -> String {
        let label = self.callee_label(expression);
        let operands = args.join(", ");
        let result = if let Some(receiver) = receiver {
            self.op(format!(
                "dyn.invoke {callee}, {receiver}({operands}) {label}"
            ))
        } else {
            let result = self.op(format!("dyn.construct {callee}({operands}) {label}"));
            self.flow.new_object(self.value_flow(&result));
            self.flow
                .seed_builtin_exception(self.body_id, self.handlers.last().cloned());
            result
        };
        self.check_call(&result, None, callee, Some(args), span);
        result
    }
}
