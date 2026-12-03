//! Shared locale and options operands for Intl calls.

use super::*;

impl FnGen<'_, '_, '_> {
    /// Evaluate all supplied operands before materializing a missing locale.
    /// The service decides when and how to consume omitted options.
    pub(super) fn intl_locale_options(
        &mut self,
        arguments: &[Argument<'_>],
    ) -> Result<(String, Option<String>)> {
        let values = self.call_arguments(arguments)?;
        Ok(self.take_intl_locale_options(values.into_iter()))
    }

    pub(super) fn take_intl_locale_options(
        &mut self,
        mut values: impl Iterator<Item = String>,
    ) -> (String, Option<String>) {
        let locales = values.next().unwrap_or_else(|| self.undefined());
        (locales, values.next())
    }

    pub(super) fn intl_locale_options_or_undefined(
        &mut self,
        arguments: &[Argument<'_>],
    ) -> Result<(String, String)> {
        let (locales, options) = self.intl_locale_options(arguments)?;
        Ok((locales, self.intl_options_or_undefined(options)))
    }

    /// Emit just the locale after the caller has folded any options.
    pub(super) fn intl_locale_only(&mut self, arguments: &[Argument<'_>]) -> Result<String> {
        let (locales, _) = self.intl_locale_options(arguments.get(..1).unwrap_or_default())?;
        Ok(locales)
    }

    pub(super) fn intl_options_or_undefined(&mut self, options: Option<String>) -> String {
        options.unwrap_or_else(|| self.undefined())
    }

    pub(super) fn intl_fixed_options(
        &mut self,
        options: Option<String>,
        operation: &str,
    ) -> String {
        match options {
            Some(options) => self.checked_object_op(format!("{operation} {options}")),
            None => self.number(0.0),
        }
    }
}

pub(super) fn default_en_us(arguments: &[Argument<'_>]) -> bool {
    matches!(arguments, [locale] if en_us_locale(locale))
}

pub(super) fn en_us_locale(locale: &Argument<'_>) -> bool {
    matches!(locale, Argument::StringLiteral(locale)
        if locale.value.as_str().is_some_and(|tag| tag.eq_ignore_ascii_case("en-US")))
}

pub(super) fn literal_option<'a, 'ast>(
    property: &'a ObjectPropertyKind<'ast>,
) -> Option<(&'a str, &'a Expression<'ast>)> {
    let ObjectPropertyKind::ObjectProperty(property) = property else {
        return None;
    };
    if property.method || property.kind != PropertyKind::Init {
        return None;
    }
    let key = match &property.key {
        PropertyKey::StaticIdentifier(name) => name.name.as_str(),
        PropertyKey::StringLiteral(name) => name.value.as_str()?,
        _ => return None,
    };
    Some((key, unwrap(&property.value)))
}
