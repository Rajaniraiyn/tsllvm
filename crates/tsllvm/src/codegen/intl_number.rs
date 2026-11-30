//! NumberFormat skeletons for unobservable literal constructor options.
use super::*;
use intl_digits::{IntlDigits, option_text};

pub(super) fn skeleton_attribute(skeleton: &str) -> String {
    format!(" {{skeleton = {}}}", mlir_str(skeleton.as_bytes()))
}

pub(super) fn number_skeleton(options: &ObjectExpression<'_>) -> Option<String> {
    let mut style = "decimal";
    let mut currency = None;
    let mut display = None;
    let mut sign = None;
    let mut digits = IntlDigits::default();
    let mut grouping = "";
    let mut sign_display = "auto";
    let mut notation = "";
    for property in &options.properties {
        let (key, value) = super::intl::literal_option(property)?;
        if digits.read(key, value)? {
            continue;
        }
        if key == "useGrouping" {
            grouping = match value {
                Expression::BooleanLiteral(value) if value.value => " group-on-aligned",
                Expression::BooleanLiteral(_) => " group-off",
                _ => match option_text(value)? {
                    "always" => " group-on-aligned",
                    "min2" => " group-min2",
                    "auto" | "true" | "false" => "",
                    _ => return None,
                },
            };
            continue;
        }
        let value = option_text(value)?;
        match key {
            "style" => style = value,
            "currency" => currency = Some(value),
            "currencyDisplay" => display = Some(value),
            "currencySign" => sign = Some(value),
            "signDisplay" => sign_display = value,
            "notation" => {
                notation = match value {
                    "standard" => "",
                    "scientific" => " scientific",
                    "engineering" => " engineering",
                    _ => return None,
                };
            }
            "localeMatcher" if matches!(value, "lookup" | "best fit") => {}
            _ => return None,
        }
    }
    if currency.is_none() && display.is_none() && sign.is_none() {
        let (prefix, precision) = match style {
            "decimal" => ("", digits.skeleton(3)?),
            "percent" => ("percent scale/100 ", digits.skeleton(0)?),
            _ => return None,
        };
        let sign = sign_skeleton(sign_display, false)?;
        return Some(format!("{prefix}{precision}{grouping}{sign}{notation}"));
    }
    if style != "currency" {
        return None;
    }
    let code = currency?;
    if code.len() != 3 || !code.bytes().all(|ch| ch.is_ascii_alphabetic()) {
        return None;
    }
    let width = match display.unwrap_or("symbol") {
        "symbol" => "",
        "narrowSymbol" => " unit-width-narrow",
        "code" => " unit-width-iso-code",
        "name" => " unit-width-full-name",
        _ => return None,
    };
    let accounting = match sign.unwrap_or("standard") {
        "standard" => false,
        "accounting" => true,
        _ => return None,
    };
    let code = code.to_ascii_uppercase();
    let precision = digits.currency_skeleton()?;
    let sign = sign_skeleton(sign_display, accounting)?;
    Some(format!(
        "currency/{code} {precision}{width}{sign}{grouping}{notation}"
    ))
}

fn sign_skeleton(value: &str, accounting: bool) -> Option<&'static str> {
    Some(match (value, accounting) {
        ("auto", false) => "",
        ("auto", true) => " sign-accounting",
        ("never", _) => " sign-never",
        ("always", false) => " sign-always",
        ("always", true) => " sign-accounting-always",
        ("exceptZero", false) => " sign-except-zero",
        ("exceptZero", true) => " sign-accounting-except-zero",
        ("negative", false) => " sign-negative",
        ("negative", true) => " sign-accounting-negative",
        _ => return None,
    })
}
