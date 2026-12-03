//! Compile immediate ListFormat calls without materializing the formatter.
use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_list_format(
        &mut self,
        call: &CallExpression<'_>,
        constructor: Span,
        arguments: &[Argument<'_>],
        method: &StaticMemberExpression<'_>,
    ) -> Result<Option<String>> {
        if has_spread(arguments) {
            return unsupported(constructor, "Intl.ListFormat constructor spread");
        }
        let fixed = arguments.first().is_some_and(en_us_locale);
        let (locales, options) = self.intl_locale_options(arguments)?;
        let operation = if fixed {
            let options = self.intl_fixed_options(options, dyn_op_name!(IntlListOptions));
            format!(
                "{dyn_op_intl_list_en_us} {options}",
                dyn_op_intl_list_en_us = crate::dyn_ops::DynOp::IntlListEnUS
            )
        } else {
            let options = self.intl_options_or_undefined(options);
            let locale = self.checked_object_op(format!(
                "{dyn_op_intl_list_resolve_locale} {locales}, {options}",
                dyn_op_intl_list_resolve_locale = crate::dyn_ops::DynOp::IntlListResolveLocale
            ));
            let style = self.checked_object_op(format!(
                "{dyn_op_intl_list_style} {options}",
                dyn_op_intl_list_style = crate::dyn_ops::DynOp::IntlListStyle
            ));
            format!(
                "{dyn_op_intl_list_at_locale} {locale}, {style}",
                dyn_op_intl_list_at_locale = crate::dyn_ops::DynOp::IntlListAtLocale
            )
        };
        let mut values = self.call_arguments(&call.arguments)?.into_iter();
        let iterable = values.next().unwrap_or_else(|| self.undefined());
        let parts = if method.property.name == "formatToParts" {
            " {parts}"
        } else {
            ""
        };
        Ok(Some(self.checked_object_op(format!(
            "{operation}, {iterable}{parts}"
        ))))
    }
}
