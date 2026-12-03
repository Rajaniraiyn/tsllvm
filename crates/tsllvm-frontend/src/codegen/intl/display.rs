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
            let configuration =
                self.checked_object_op(format!("dyn.intl.display_options {options}"));
            (None, configuration)
        } else {
            let locale = self.val();
            let configuration = self.val();
            self.line(format!(
                "{locale}, {configuration} = dyn.intl.display_configure {locales}, {options}"
            ));
            self.check_builtin_exception(&locale);
            (Some(locale), configuration)
        };
        let mut arguments = self.call_arguments(&call.arguments)?.into_iter();
        let code = arguments.next().unwrap_or_else(|| self.undefined());
        let lookup = match locale {
            Some(locale) => format!("dyn.intl.display_name {locale}, {configuration}, {code}"),
            None => format!("dyn.intl.display_name_en_us {configuration}, {code}"),
        };
        Ok(Some(self.checked_object_op(lookup)))
    }
}
