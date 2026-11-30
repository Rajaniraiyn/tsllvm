//! DateTimeFormat patterns for unobservable literal constructor options.
use super::*;

pub(super) fn date_options(options: &ObjectExpression<'_>) -> Option<(String, bool)> {
    let mut weekday = "";
    let mut era = "";
    let mut year = "";
    let mut month = "";
    let mut day = "";
    let mut hour = "";
    let mut minute = "";
    let mut second = "";
    let mut fraction = "";
    let mut zone_name = "";
    let mut utc = false;
    let mut hour12 = true;
    for property in &options.properties {
        let (key, value) = super::intl::literal_option(property)?;
        if let ("hour12", Expression::BooleanLiteral(value)) = (key, value) {
            hour12 = value.value;
            continue;
        }
        if let ("fractionalSecondDigits", Expression::NumericLiteral(value)) = (key, value) {
            fraction = match value.value.floor() {
                1.0 => "S",
                2.0 => "SS",
                3.0 => "SSS",
                _ => return None,
            };
            if value.value > 3.0 {
                return None;
            }
            continue;
        }
        let Expression::StringLiteral(value) = value else {
            return None;
        };
        let value = value.value.as_str()?;
        match key {
            "weekday" => weekday = names(value, ["EEEEE", "EEEE", "EEE"])?,
            "era" => era = names(value, ["GGGGG", "GGGG", "GGG"])?,
            "year" => year = digits(value, ["y", "yy"])?,
            "month" => {
                month = names(value, ["MMMMM", "MMMM", "MMM"])
                    .or_else(|| digits(value, ["M", "MM"]))?;
            }
            "day" => day = digits(value, ["d", "dd"])?,
            "hour" => hour = digits(value, ["h", "hh"])?,
            "minute" => minute = digits(value, ["m", "mm"])?,
            "second" => second = digits(value, ["s", "ss"])?,
            "timeZone" if value.eq_ignore_ascii_case("UTC") => utc = true,
            "timeZoneName" => {
                zone_name = match value {
                    "short" => "z",
                    "long" => "zzzz",
                    "shortOffset" => "O",
                    "longOffset" => "OOOO",
                    "shortGeneric" => "v",
                    "longGeneric" => "vvvv",
                    _ => return None,
                };
            }
            "formatMatcher" if matches!(value, "basic" | "best fit") => {}
            _ => return None,
        }
    }
    if !hour12 && !hour.is_empty() {
        hour = if hour == "h" { "H" } else { "HH" };
    }
    let defaults = [weekday, year, month, day, hour, minute, second, fraction]
        .iter()
        .all(|field| field.is_empty());
    let date = if defaults { "yMd" } else { "" };
    let skeleton = [
        weekday, era, year, month, day, hour, minute, second, fraction, zone_name, date,
    ]
    .concat();
    Some((skeleton, utc))
}

fn names<'a>(value: &str, [narrow, long, short]: [&'a str; 3]) -> Option<&'a str> {
    match value {
        "narrow" => Some(narrow),
        "long" => Some(long),
        "short" => Some(short),
        _ => None,
    }
}

fn digits<'a>(value: &str, [numeric, two_digits]: [&'a str; 2]) -> Option<&'a str> {
    match value {
        "numeric" => Some(numeric),
        "2-digit" => Some(two_digits),
        _ => None,
    }
}
