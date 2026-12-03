//! Scalar Segmenter lowering for a proven immediate containing operation.
use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_segment_containing(
        &mut self,
        call: &CallExpression<'_>,
    ) -> Result<Option<String>> {
        let Expression::StaticMemberExpression(containing) = unwrap(&call.callee) else {
            return Ok(None);
        };
        let Expression::CallExpression(segment_call) = unwrap(&containing.object) else {
            return Ok(None);
        };
        let Expression::StaticMemberExpression(segment) = unwrap(&segment_call.callee) else {
            return Ok(None);
        };
        let Expression::NewExpression(fresh) = unwrap(&segment.object) else {
            return Ok(None);
        };
        let Expression::StaticMemberExpression(factory) = unwrap(&fresh.callee) else {
            return Ok(None);
        };
        let Expression::Identifier(owner) = unwrap(&factory.object) else {
            return Ok(None);
        };
        if owner.name != "Intl"
            || self.symbol(owner).is_some()
            || self.script_global(owner).is_some()
            || factory.property.name != "Segmenter"
            || segment.property.name != "segment"
            || containing.property.name != "containing"
        {
            return Ok(None);
        }
        if self.intl_global_observable()
            || self.intl_prototype_observable()
            || call.optional
            || containing.optional
            || segment_call.optional
            || segment.optional
            || factory.optional
            || has_spread(&fresh.arguments)
            || has_spread(&segment_call.arguments)
            || has_spread(&call.arguments)
        {
            return Ok(None);
        }
        let explicit_en_us = fresh.arguments.first().is_some_and(en_us_locale);
        let (locales, options) = self.intl_locale_options(&fresh.arguments)?;
        let (locale, granularity) = if explicit_en_us {
            let granularity = self.intl_fixed_options(options, dyn_op_name!(IntlSegmentOptions));
            (None, granularity)
        } else {
            let options = self.intl_options_or_undefined(options);
            let locale = self.val();
            let granularity = self.val();
            self.line(format!(
                "{locale}, {granularity} = {dyn_op_intl_segment_configure} {locales}, {options}",
                dyn_op_intl_segment_configure = crate::dyn_ops::DynOp::IntlSegmentConfigure
            ));
            self.check_builtin_exception(&locale);
            (Some(locale), granularity)
        };
        let mut arguments = self.call_arguments(&segment_call.arguments)?.into_iter();
        let input = arguments.next().unwrap_or_else(|| self.undefined());
        let text = self.unary(UnOp::ToString, &input);
        let mut arguments = self.call_arguments(&call.arguments)?.into_iter();
        let index = arguments.next().unwrap_or_else(|| self.undefined());
        let containing = match locale {
            Some(locale) => {
                format!(
                    "{dyn_op_intl_segment_containing} {locale}, {granularity}, {text}, {index}",
                    dyn_op_intl_segment_containing = crate::dyn_ops::DynOp::IntlSegmentContaining
                )
            }
            None => format!(
                "{dyn_op_intl_segment_containing_en_us} {granularity}, {text}, {index}",
                dyn_op_intl_segment_containing_en_us =
                    crate::dyn_ops::DynOp::IntlSegmentContainingEnUS
            ),
        };
        Ok(Some(self.checked_object_op(containing)))
    }
}
