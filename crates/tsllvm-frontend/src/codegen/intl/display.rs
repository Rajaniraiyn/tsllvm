//! Native DisplayNames operations for immediate, unobservable receivers.
use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_display_name(
        &mut self,
        call: &CallExpression<'_>,
        constructor: Span,
        arguments: &[Argument<'_>],
    ) -> Result<Option<String>> {
        if has_spread(arguments) {
            return unsupported(constructor, "Intl.DisplayNames constructor spread");
        }
        let explicit_en_us = arguments.first().is_some_and(en_us_locale);
        let (locales, options) = self.intl_locale_options_or_undefined(arguments)?;
        let (locale, configuration) = if explicit_en_us {
            let configuration = self.checked_object_op(format!(
                "{dyn_op_intl_display_options} {options}",
                dyn_op_intl_display_options = crate::dyn_ops::DynOp::IntlDisplayOptions
            ));
            (None, configuration)
        } else {
            let locale = self.val();
            let configuration = self.val();
            self.line(format!(
                "{locale}, {configuration} = {dyn_op_intl_display_configure} {locales}, {options}",
                dyn_op_intl_display_configure = crate::dyn_ops::DynOp::IntlDisplayConfigure
            ));
            self.check_builtin_exception(&locale);
            (Some(locale), configuration)
        };
        let mut arguments = self.call_arguments(&call.arguments)?.into_iter();
        let code = arguments.next().unwrap_or_else(|| self.undefined());
        let lookup = match locale {
            Some(locale) => format!(
                "{dyn_op_intl_display_name} {locale}, {configuration}, {code}",
                dyn_op_intl_display_name = crate::dyn_ops::DynOp::IntlDisplayName
            ),
            None => format!(
                "{dyn_op_intl_display_name_en_us} {configuration}, {code}",
                dyn_op_intl_display_name_en_us = crate::dyn_ops::DynOp::IntlDisplayNameEnUS
            ),
        };
        Ok(Some(self.checked_object_op(lookup)))
    }
}
