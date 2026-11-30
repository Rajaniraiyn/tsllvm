//! RelativeTimeFormat options for an unobservable literal constructor.
use super::*;

pub(super) fn relative_options(options: &ObjectExpression<'_>) -> Option<u32> {
    let mut style = 0;
    let mut automatic = false;
    for property in &options.properties {
        let (key, value) = super::intl::literal_option(property)?;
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
