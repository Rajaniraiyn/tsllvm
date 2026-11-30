//! Collator attributes for unobservable literal constructor options.
use super::*;

pub(super) fn collator_options(options: &ObjectExpression<'_>) -> Option<u32> {
    let mut sensitivity = 0;
    let mut case_first = 0;
    let mut numeric = 0;
    let mut punctuation = 0;
    for property in &options.properties {
        let (key, value) = super::intl::literal_option(property)?;
        match (key, value) {
            ("usage", Expression::StringLiteral(value)) if value.value.as_str() == Some("sort") => {
            }
            ("sensitivity", Expression::StringLiteral(value)) => {
                sensitivity = match value.value.as_str()? {
                    "base" => 1,
                    "accent" => 2,
                    "case" => 3,
                    "variant" => 4,
                    _ => return None,
                };
            }
            ("caseFirst", Expression::StringLiteral(value)) => {
                case_first = match value.value.as_str()? {
                    "false" => 1,
                    "upper" => 2,
                    "lower" => 3,
                    _ => return None,
                };
            }
            ("numeric", Expression::BooleanLiteral(value)) => numeric = 1 + u32::from(value.value),
            ("ignorePunctuation", Expression::BooleanLiteral(value)) => {
                punctuation = 1 + u32::from(value.value);
            }
            _ => return None,
        }
    }
    // Match the native provider's sensitivity, case-first, and switch fields.
    Some(sensitivity | (case_first << 3) | (numeric << 5) | (punctuation << 7))
}
