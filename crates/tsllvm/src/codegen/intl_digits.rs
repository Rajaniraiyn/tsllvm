//! Shared NumberFormat and PluralRules precision for literal options.
use super::*;

#[derive(Default)]
pub(super) struct IntlDigits {
    minimum_integer: Option<usize>,
    minimum_fraction: Option<usize>,
    maximum_fraction: Option<usize>,
    minimum_significant: Option<usize>,
    maximum_significant: Option<usize>,
    rounding: Option<&'static str>,
    hide_whole_fraction: bool,
}

impl IntlDigits {
    /// A false result leaves a service-specific option for the caller.
    pub(super) fn read(&mut self, key: &str, value: &Expression<'_>) -> Option<bool> {
        match key {
            "minimumIntegerDigits" => self.minimum_integer = Some(digit(value, 1, 21)?),
            "minimumFractionDigits" => self.minimum_fraction = Some(digit(value, 0, 100)?),
            "maximumFractionDigits" => self.maximum_fraction = Some(digit(value, 0, 100)?),
            "minimumSignificantDigits" => self.minimum_significant = Some(digit(value, 1, 21)?),
            "maximumSignificantDigits" => self.maximum_significant = Some(digit(value, 1, 21)?),
            "roundingMode" => {
                self.rounding = Some(match option_text(value)? {
                    "ceil" => "ceiling",
                    "floor" => "floor",
                    "expand" => "up",
                    "trunc" => "down",
                    "halfCeil" => "half-ceiling",
                    "halfFloor" => "half-floor",
                    "halfExpand" => "half-up",
                    "halfTrunc" => "half-down",
                    "halfEven" => "half-even",
                    _ => return None,
                });
            }
            "trailingZeroDisplay" => {
                self.hide_whole_fraction = match option_text(value)? {
                    "auto" => false,
                    "stripIfInteger" => true,
                    _ => return None,
                };
            }
            _ => return Some(false),
        }
        Some(true)
    }

    pub(super) fn skeleton(&self, default_maximum: usize) -> Option<String> {
        self.skeleton_with_default(Some(default_maximum), false)
    }

    pub(super) fn compact_skeleton(&self, default_maximum: usize) -> Option<String> {
        self.skeleton_with_default(Some(default_maximum), true)
    }

    pub(super) fn currency_skeleton(&self) -> Option<String> {
        self.skeleton_with_default(None, false)
    }

    fn skeleton_with_default(
        &self,
        default_maximum: Option<usize>,
        compact: bool,
    ) -> Option<String> {
        let mut precision = if self.minimum_significant.is_some()
            || self.maximum_significant.is_some()
        {
            let minimum = self.minimum_significant.unwrap_or(1);
            let maximum = self.maximum_significant.unwrap_or(21);
            format!(
                "{}{}",
                "@".repeat(minimum),
                "#".repeat(maximum.checked_sub(minimum)?)
            )
        } else if self.minimum_fraction.is_none() && self.maximum_fraction.is_none() && compact {
            "precision-integer/@#r".to_owned()
        } else if self.minimum_fraction.is_none()
            && self.maximum_fraction.is_none()
            && default_maximum.is_none()
        {
            "precision-currency-standard".to_owned()
        } else {
            let minimum = self.minimum_fraction.or(default_maximum.map(|_| 0))?;
            let maximum = self
                .maximum_fraction
                .or_else(|| default_maximum.map(|d| d.max(minimum)))?;
            fraction_skeleton(minimum, maximum)?
        };
        if self.hide_whole_fraction {
            precision.push_str("/w");
        }
        let rounding = self.rounding.unwrap_or("half-up");
        let _ = write!(precision, " rounding-mode-{rounding}");
        if let Some(width) = self.minimum_integer {
            let _ = write!(precision, " integer-width/*{}", "0".repeat(width));
        }
        Some(precision)
    }
}

fn fraction_skeleton(minimum: usize, maximum: usize) -> Option<String> {
    if maximum == 0 && minimum == 0 {
        return Some("precision-integer".to_owned());
    }
    Some(format!(
        ".{}{}",
        "0".repeat(minimum),
        "#".repeat(maximum.checked_sub(minimum)?)
    ))
}

fn digit(value: &Expression<'_>, min: u8, max: u8) -> Option<usize> {
    let Expression::NumericLiteral(value) = value else {
        return None;
    };
    (f64::from(min)..=f64::from(max))
        .contains(&value.value)
        .then_some(value.value as usize)
}

pub(super) fn option_text<'a>(value: &'a Expression<'_>) -> Option<&'a str> {
    let Expression::StringLiteral(value) = value else {
        return None;
    };
    value.value.as_str()
}
