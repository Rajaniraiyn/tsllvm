use super::*;

pub(super) enum CallTargetUse {
    Call,
    Property(Span),
}

impl FnGen<'_, '_, '_> {
    pub(super) fn evaluate_call_target(
        &mut self,
        callee: &Expression<'_>,
        use_: CallTargetUse,
    ) -> Result<(String, String, Option<usize>)> {
        if let Some(member) = callee.as_member_expression() {
            if let Some(value) = self.linked_member(member)? {
                return Ok((value, self.linked_receiver(member)?, None));
            }
            let reference = self.member_reference(member)?;
            let (value, intrinsic) = match use_ {
                CallTargetUse::Call => self.get_call_reference(&reference, member.span()),
                CallTargetUse::Property(span) => (self.get_reference(&reference, span), None),
            };
            return Ok((value, reference.receiver, intrinsic));
        }
        let (value, receiver) = match callee {
            Expression::ChainExpression(chain) => self.chain_call_target(chain)?,
            _ => (self.expr(callee)?, self.undefined()),
        };
        Ok((value, receiver, None))
    }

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
                "{dyn_op_invoke} {callee}, {receiver}({operands}) {label}",
                dyn_op_invoke = crate::dyn_ops::DynOp::Invoke
            ))
        } else {
            let result = self.op(format!(
                "{dyn_op_construct} {callee}({operands}) {label}",
                dyn_op_construct = crate::dyn_ops::DynOp::Construct
            ));
            self.flow.new_object(self.value_flow(&result));
            self.flow
                .seed_builtin_exception(self.body_id, self.handlers.last().cloned());
            result
        };
        self.check_call(&result, None, callee, Some(args), span);
        result
    }
}
