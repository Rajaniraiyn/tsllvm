//! NumberFormat skeletons for unobservable literal constructor options.
use super::*;

pub(super) fn number_skeleton(options: &ObjectExpression<'_>) -> Option<String> {
    let mut style = "decimal";
    let mut currency = None;
    let mut display = None;
    let mut sign = None;
    for property in &options.properties {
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
        let Expression::StringLiteral(value) = unwrap(&property.value) else {
            return None;
        };
        let value = value.value.as_str()?;
        match key {
            "style" => style = value,
            "currency" => currency = Some(value),
            "currencyDisplay" => display = Some(value),
            "currencySign" => sign = Some(value),
            _ => return None,
        }
    }
    if currency.is_none() && display.is_none() && sign.is_none() {
        match style {
            "decimal" => return Some(".### rounding-mode-half-up".to_owned()),
            "percent" => {
                return Some(
                    "percent scale/100 precision-integer rounding-mode-half-up".to_owned(),
                );
            }
            _ => {}
        }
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
    let sign = match sign.unwrap_or("standard") {
        "standard" => "",
        "accounting" => " sign-accounting",
        _ => return None,
    };
    let code = code.to_ascii_uppercase();
    Some(format!(
        "currency/{code} precision-currency-standard rounding-mode-half-up{width}{sign}"
    ))
}
