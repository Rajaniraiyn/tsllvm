//! Collator attributes for unobservable literal constructor options.
use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn resolve_collator_options(
        &mut self,
        locales: &str,
        options: &str,
        locale_compare: bool,
    ) -> String {
        let attributes = if locale_compare {
            " {locale_compare}"
        } else {
            ""
        };
        self.checked_object_op(format!(
            "{dyn_op_intl_collator_options} {locales}, {options}{attributes}",
            dyn_op_intl_collator_options = crate::dyn_ops::DynOp::IntlCollatorOptions
        ))
    }
}

pub(super) fn collator_attributes(options: &ObjectExpression<'_>) -> Option<String> {
    let mut sensitivity = 0;
    let mut case_first = 0;
    let mut numeric = 0;
    let mut punctuation = 0;
    let mut search = false;
    let mut collation = None;
    for property in &options.properties {
        let (key, value) = literal_option(property)?;
        match (key, value) {
            ("usage", Expression::StringLiteral(value)) => {
                search = match value.value.as_str()? {
                    "sort" => false,
                    "search" => true,
                    _ => return None,
                };
            }
            ("localeMatcher", Expression::StringLiteral(value))
                if matches!(value.value.as_str()?, "lookup" | "best fit") => {}
            ("collation", Expression::StringLiteral(value)) => {
                let name = value.value.as_str()?;
                if !name.split('-').all(|part| {
                    (3..=8).contains(&part.len())
                        && part.bytes().all(|byte| byte.is_ascii_alphanumeric())
                }) {
                    return None;
                }
                collation = Some(name);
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
    let flags = sensitivity | (case_first << 3) | (numeric << 5) | (punctuation << 7);
    let flags = flags | (u32::from(search) << 9);
    let collation = collation
        .map(|value| format!(", collation = {}", mlir_str(value.as_bytes())))
        .unwrap_or_default();
    Some(format!(" {{options = {flags} : i32{collation}}}"))
}
