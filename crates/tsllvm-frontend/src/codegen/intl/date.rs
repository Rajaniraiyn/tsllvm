//! DateTimeFormat patterns for unobservable literal constructor options.
use super::*;

pub(super) enum DatePattern {
    Fields(String),
    Styles(u32),
}

impl DatePattern {
    pub(super) fn attributes(&self, flags: &str) -> String {
        match self {
            Self::Fields(skeleton) => {
                format!(" {{skeleton = {}{flags}}}", mlir_str(skeleton.as_bytes()))
            }
            Self::Styles(styles) => format!(" {{styles = {styles} : i32{flags}}}"),
        }
    }
}

#[derive(Clone, Copy)]
pub(super) enum DateDefaults {
    Formatter,
    Date,
    Time,
    All,
}

pub(super) enum DateZone<'source> {
    Host,
    Utc,
    Named(&'source [u8]),
}

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_date_method_with_options(
        &mut self,
        call: &CallExpression<'_>,
        object: &Expression<'_>,
        options: &ObjectExpression<'_>,
        defaults: DateDefaults,
    ) -> Result<String> {
        let Some((pattern, zone)) = date_options(options, defaults) else {
            let mode = match defaults {
                DateDefaults::All => 0,
                DateDefaults::Date => 1,
                DateDefaults::Time => 2,
                DateDefaults::Formatter => unreachable!("Date method has required fields"),
            };
            return self.intl_date_method_runtime(call, object, mode);
        };
        let receiver = self.expr(object)?;
        self.call_arguments(&call.arguments)?;
        let (operand, flags) = match zone {
            DateZone::Host => (String::new(), ", dateReceiver"),
            DateZone::Utc => (String::new(), ", utc, dateReceiver"),
            DateZone::Named(zone) => {
                let literal = self.string(zone);
                (format!(" zone {literal}"), ", dateReceiver")
            }
        };
        let attributes = pattern.attributes(flags);
        Ok(self.checked_object_op(format!(
            "{dyn_op_intl_date_en_us} {receiver}{operand}{attributes}",
            dyn_op_intl_date_en_us = crate::dyn_ops::DynOp::IntlDateEnUS
        )))
    }

    pub(super) fn intl_date_format_runtime(
        &mut self,
        call: &CallExpression<'_>,
        arguments: &[Argument<'_>],
        parts: bool,
    ) -> Result<Option<String>> {
        let (locale, fields, zone, flags) = self.configure_intl_date(arguments)?;
        let mut values = self.call_arguments(&call.arguments)?.into_iter();
        let value = values.next().unwrap_or_else(|| self.undefined());
        let attributes = if parts { " {parts}" } else { "" };
        Ok(Some(self.checked_object_op(format!(
            "{dyn_op_intl_date_configured} {locale}, {fields}, {zone}, {flags}, {value}{attributes}", dyn_op_intl_date_configured = crate::dyn_ops::DynOp::IntlDateConfigured
        ))))
    }

    fn configure_intl_date(
        &mut self,
        arguments: &[Argument<'_>],
    ) -> Result<(String, String, String, String)> {
        let (locales, options) = self.intl_locale_options_or_undefined(arguments)?;
        let locale = self.val();
        let fields = self.val();
        let zone = self.val();
        let flags = self.val();
        self.line(format!(
            "{locale}, {fields}, {zone}, {flags} = {dyn_op_intl_date_configure} {locales}, {options}", dyn_op_intl_date_configure = crate::dyn_ops::DynOp::IntlDateConfigure
        ));
        self.check_builtin_exception(&locale);
        Ok((locale, fields, zone, flags))
    }

    pub(super) fn intl_date_range_runtime(
        &mut self,
        call: &CallExpression<'_>,
        arguments: &[Argument<'_>],
        parts: bool,
    ) -> Result<Option<String>> {
        let (locale, fields, zone, flags) = self.configure_intl_date(arguments)?;
        let mut values = self.call_arguments(&call.arguments)?.into_iter();
        let start = values.next().unwrap_or_else(|| self.undefined());
        let end = values.next().unwrap_or_else(|| self.undefined());
        let attributes = if parts { " {parts}" } else { "" };
        Ok(Some(self.checked_object_op(format!(
            "{dyn_op_intl_date_range} {locale}, {fields}, {zone}, {flags}, {start}, {end}{attributes}", dyn_op_intl_date_range = crate::dyn_ops::DynOp::IntlDateRange
        ))))
    }

    pub(super) fn intl_date_method_runtime(
        &mut self,
        call: &CallExpression<'_>,
        object: &Expression<'_>,
        mode: u32,
    ) -> Result<String> {
        let receiver = self.expr(object)?;
        let (locales, options) = self.intl_locale_options_or_undefined(&call.arguments)?;
        Ok(self.checked_object_op(format!(
            "{dyn_op_intl_date_method_options} {receiver}, {locales}, {options}, {mode}",
            dyn_op_intl_date_method_options = crate::dyn_ops::DynOp::IntlDateMethodOptions
        )))
    }
}

pub(super) fn date_options<'source>(
    options: &'source ObjectExpression<'_>,
    defaults: DateDefaults,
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
        let (key, value) = literal_option(property)?;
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
    let empty_date = [weekday, year, month, day]
        .iter()
        .all(|field| field.is_empty());
    let empty_time = [hour, minute, second, fraction]
        .iter()
        .all(|field| field.is_empty());
    if date_style != 0 || time_style != 0 {
        if !empty_date
            || !empty_time
            || !era.is_empty()
            || !zone_name.is_empty()
            || hour12.is_some()
            || (matches!(defaults, DateDefaults::Date) && time_style != 0)
            || (matches!(defaults, DateDefaults::Time) && date_style != 0)
        {
            return None;
        }
        return Some((DatePattern::Styles(date_style | (time_style << 3)), zone));
    }

    let (default_date, default_time) = match defaults {
        DateDefaults::Formatter => (empty_date && empty_time, false),
        DateDefaults::Date => (empty_date, false),
        DateDefaults::Time => (false, empty_time),
        DateDefaults::All => (empty_date && empty_time, empty_date && empty_time),
    };
    let date = if default_date { "yMd" } else { "" };
    let time = if !default_time {
        ""
    } else if hour12 == Some(false) {
        "Hms"
    } else {
        "hms"
    };
    let skeleton = [
        weekday, era, year, month, day, hour, minute, second, fraction, zone_name, date, time,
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
