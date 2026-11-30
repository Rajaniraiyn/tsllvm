//! PluralRules configuration for an unobservable literal constructor.
use super::*;
use intl_digits::{IntlDigits, option_text};

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_plural_at_locale(
        &mut self,
        call: &CallExpression<'_>,
        constructor: Span,
        arguments: &[Argument<'_>],
        range: bool,
    ) -> Result<Option<String>> {
        if iterators::has_spread(arguments) {
            return unsupported(constructor, "Intl.PluralRules constructor spread");
        }
        let mut constructor_args = self.call_arguments(arguments)?.into_iter();
        let locales = constructor_args.next().unwrap_or_else(|| self.undefined());
        let options = constructor_args.next().unwrap_or_else(|| self.undefined());
        let locale = self.val();
        let skeleton = self.val();
        let ordinal = self.val();
        self.line(format!(
            "{locale}, {skeleton}, {ordinal} = dyn.intl.plural_configure {locales}, {options}"
        ));
        self.check_builtin_exception(&locale);
        let mut values = self.call_arguments(&call.arguments)?.into_iter();
        let value = values.next().unwrap_or_else(|| self.undefined());
        if range {
            let end = values.next().unwrap_or_else(|| self.undefined());
            return Ok(Some(self.checked_object_op(format!(
                "dyn.intl.plural_range {locale}, {skeleton}, {ordinal}, {value}, {end}"
            ))));
        }
        Ok(Some(self.checked_object_op(format!(
            "dyn.intl.plural_at_locale {locale}, {skeleton}, {ordinal}, {value}"
        ))))
    }
}

pub(super) fn plural_options(options: &ObjectExpression<'_>) -> Option<(String, bool)> {
    let mut ordinal = false;
    let mut digits = IntlDigits::default();
    for property in &options.properties {
        let (key, value) = super::intl::literal_option(property)?;
        if digits.read(key, value)? {
            continue;
        }
        match (key, option_text(value)?) {
            ("type", "cardinal") => ordinal = false,
            ("type", "ordinal") => ordinal = true,
            ("localeMatcher", "lookup" | "best fit") | ("notation", "standard") => {}
            _ => return None,
        }
    }
    Some((digits.skeleton(3)?, ordinal))
}
