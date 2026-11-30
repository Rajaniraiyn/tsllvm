//! DateTimeFormat patterns for unobservable literal constructor options.
use super::*;

pub(super) enum DatePattern {
    Fields(String),
    Styles(u32),
}

pub(super) enum DateZone<'source> {
    Host,
    Utc,
    Named(&'source [u8]),
}

pub(super) fn date_options<'source>(
    options: &'source ObjectExpression<'_>,
) -> Option<(DatePattern, DateZone<'source>)> {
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
    let mut zone = DateZone::Host;
    let mut hour12 = None;
    let mut date_style = 0;
    let mut time_style = 0;
    for property in &options.properties {
        let (key, value) = super::intl::literal_option(property)?;
        if let ("hour12", Expression::BooleanLiteral(value)) = (key, value) {
            hour12 = Some(value.value);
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
        if key == "timeZone" {
            let text = value.value.as_bytes();
            zone = if text.eq_ignore_ascii_case(b"UTC") {
                DateZone::Utc
            } else {
                DateZone::Named(text)
            };
            continue;
        }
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
            "dateStyle" => date_style = style(value)?,
            "timeStyle" => time_style = style(value)?,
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
    if hour12 == Some(false) && !hour.is_empty() {
        hour = if hour == "h" { "H" } else { "HH" };
    }
    let defaults = [weekday, year, month, day, hour, minute, second, fraction]
        .iter()
        .all(|field| field.is_empty());
    if date_style != 0 || time_style != 0 {
        if !defaults || !era.is_empty() || !zone_name.is_empty() || hour12.is_some() {
            return None;
        }
        return Some((DatePattern::Styles(date_style | (time_style << 3)), zone));
    }
    let date = if defaults { "yMd" } else { "" };
    let skeleton = [
        weekday, era, year, month, day, hour, minute, second, fraction, zone_name, date,
    ]
    .concat();
    Some((DatePattern::Fields(skeleton), zone))
}

fn style(value: &str) -> Option<u32> {
    Some(match value {
        "full" => 1,
        "long" => 2,
        "medium" => 3,
        "short" => 4,
        _ => return None,
    })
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
