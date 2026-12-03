//! RelativeTimeFormat options for an unobservable literal constructor.
use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_relative_format(
        &mut self,
        call: &CallExpression<'_>,
        constructor: Span,
        arguments: &[Argument<'_>],
        parts: bool,
    ) -> Result<Option<String>> {
        if has_spread(arguments) {
            return unsupported(constructor, "Intl.RelativeTimeFormat constructor spread");
        }
        let fixed = match arguments {
            [locale] if en_us_locale(locale) => Some(0),
            [locale, Argument::ObjectExpression(options), ..]
                if en_us_locale(locale) && !self.intl_prototype_observable() =>
            {
                relative_options(options)
            }
            _ => None,
        };
        let configured = if fixed.is_none() {
            let (locales, options) = self.intl_locale_options_or_undefined(arguments)?;
            let locale = self.val();
            let flags = self.val();
            self.line(format!(
                "{locale}, {flags} = {dyn_op_intl_relative_configure} {locales}, {options}",
                dyn_op_intl_relative_configure = crate::dyn_ops::DynOp::IntlRelativeConfigure
            ));
            self.check_builtin_exception(&locale);
            Some((locale, flags))
        } else {
            self.call_arguments(arguments)?;
            None
        };
        let mut values = self.call_arguments(&call.arguments)?.into_iter();
        let value = values.next().unwrap_or_else(|| self.undefined());
        let unit = values.next().unwrap_or_else(|| self.undefined());
        let operation = if let Some((locale, flags)) = configured {
            let attributes = if parts { " {parts}" } else { "" };
            format!(
                "{dyn_op_intl_relative_at_locale} {locale}, {flags}, {value}, {unit}{attributes}",
                dyn_op_intl_relative_at_locale = crate::dyn_ops::DynOp::IntlRelativeAtLocale
            )
        } else {
            let flags = fixed.expect("static options already selected");
            let attributes = if parts { ", parts" } else { "" };
            format!(
                "{dyn_op_intl_relative_en_us} {value}, {unit} {{options = {flags} : i32{attributes}}}",
                dyn_op_intl_relative_en_us = crate::dyn_ops::DynOp::IntlRelativeEnUS
            )
        };
        Ok(Some(self.checked_object_op(operation)))
    }
}

pub(super) fn relative_options(options: &ObjectExpression<'_>) -> Option<u32> {
    let mut style = 0;
    let mut automatic = false;
    for property in &options.properties {
        let (key, value) = literal_option(property)?;
        let Expression::StringLiteral(value) = value else {
            return None;
        };
        match (key, value.value.as_str()?) {
            ("style", "long") => style = 0,
            ("style", "short") => style = 1,
            ("style", "narrow") => style = 2,
            ("numeric", "always") => automatic = false,
            ("numeric", "auto") => automatic = true,
            ("localeMatcher", "lookup" | "best fit") => {}
            _ => return None,
        }
    }
    Some(style | (u32::from(automatic) << 2))
}
