//! PluralRules configuration for an unobservable literal constructor.
use super::*;
use intl_digits::{IntlDigits, option_text};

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
