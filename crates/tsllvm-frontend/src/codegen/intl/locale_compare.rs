//! Compile named localeCompare calls with a receiver check and ordinary invoke path.
use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_guarded_locale_compare(
        &mut self,
        call: &CallExpression<'_>,
    ) -> Result<Option<String>> {
        let callee = unwrap(&call.callee);
        let Some(member) = callee.as_member_expression() else {
            return Ok(None);
        };
        let Some((object, "localeCompare")) = objects::literal_member_key(member) else {
            return Ok(None);
        };
        if (matches!(member, MemberExpression::StaticMemberExpression(_))
            && matches!(
                unwrap(object),
                Expression::StringLiteral(_) | Expression::TemplateLiteral(_)
            ))
            || matches!(unwrap(object), Expression::Super(_))
            || self.intl_prototype_observable()
            || call.optional
            || has_spread(&call.arguments)
        {
            return Ok(None);
        }
        let receiver = self.expr(object)?;
        let function = self.checked_object_op(format!(
            "{dyn_op_intl_locale_compare_lookup} {receiver}",
            dyn_op_intl_locale_compare_lookup = crate::dyn_ops::DynOp::IntlLocaleCompareLookup
        ));
        let args = self.call_arguments(&call.arguments)?;
        let label = self.callee_label(callee);
        let result = self.op(format!(
            "{dyn_op_intl_locale_compare_invoke} {function}, {receiver}({}) {label}",
            args.join(", "),
            dyn_op_intl_locale_compare_invoke = crate::dyn_ops::DynOp::IntlLocaleCompareInvoke
        ));
        self.check_call(&result, None, &function, Some(&args), call.span);
        Ok(Some(result))
    }
}
