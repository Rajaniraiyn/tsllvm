//! Shared NumberFormat and PluralRules precision for literal options.
use super::*;

#[derive(Default)]
pub(super) struct IntlDigits {
    minimum_integer: Option<usize>,
    minimum_fraction: Option<usize>,
    maximum_fraction: Option<usize>,
    minimum_significant: Option<usize>,
    maximum_significant: Option<usize>,
    increment: Option<usize>,
    priority: RoundingPriority,
    rounding: Option<&'static str>,
    hide_whole_fraction: bool,
}

#[derive(Default, PartialEq, Eq)]
enum RoundingPriority {
    #[default]
    Auto,
    More,
    Less,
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
            "roundingIncrement" => {
                let increment = digit(value, 1, 5000)?;
                if !matches!(
                    increment,
                    1 | 2
                        | 5
                        | 10
                        | 20
                        | 25
                        | 50
                        | 100
                        | 200
                        | 250
                        | 500
                        | 1000
                        | 2000
                        | 2500
                        | 5000
                ) {
                    return None;
                }
                self.increment = Some(increment);
            }
            "roundingPriority" => {
                self.priority = match option_text(value)? {
                    "auto" => RoundingPriority::Auto,
                    "morePrecision" => RoundingPriority::More,
                    "lessPrecision" => RoundingPriority::Less,
                    _ => return None,
                };
            }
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
        let increment = self.increment.unwrap_or(1);
        let mut precision = if self.priority != RoundingPriority::Auto {
            if increment != 1 {
                return None;
            }
            let fraction = self.fraction_precision(default_maximum, increment)?;
            let significant = self.significant_precision()?;
            let mode = if self.priority == RoundingPriority::More {
                'r'
            } else {
                's'
            };
            format!("{fraction}/{significant}{mode}")
        } else if self.minimum_significant.is_some() || self.maximum_significant.is_some() {
            if increment != 1 {
                return None;
            }
            self.significant_precision()?
        } else if self.minimum_fraction.is_none() && self.maximum_fraction.is_none() && compact {
            if increment != 1 {
                return None;
            }
            "precision-integer/@#r".to_owned()
        } else if self.minimum_fraction.is_none()
            && self.maximum_fraction.is_none()
            && default_maximum.is_none()
            && increment == 1
        {
            "precision-currency-standard".to_owned()
        } else {
            self.fraction_precision(default_maximum, increment)?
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

    fn significant_precision(&self) -> Option<String> {
        let minimum = self.minimum_significant.unwrap_or(1);
        let maximum = self.maximum_significant.unwrap_or(21);
        Some(format!(
            "{}{}",
            "@".repeat(minimum),
            "#".repeat(maximum.checked_sub(minimum)?)
        ))
    }

    fn fraction_precision(
        &self,
        default_maximum: Option<usize>,
        increment: usize,
    ) -> Option<String> {
        let minimum = self.minimum_fraction.or(default_maximum.map(|_| 0))?;
        let maximum = self
            .maximum_fraction
            .or_else(|| default_maximum.map(|maximum| maximum.max(minimum)))?;
        if increment == 1 {
            fraction_skeleton(minimum, maximum)
        } else if minimum == maximum {
            Some(increment_skeleton(increment, minimum))
        } else {
            None
        }
    }
}

fn increment_skeleton(increment: usize, scale: usize) -> String {
    let digits = format!("{increment:0width$}", width = scale + 1);
    if scale == 0 {
        return format!("precision-increment/{digits}");
    }
    let (integer, fraction) = digits.split_at(digits.len() - scale);
    format!("precision-increment/{integer}.{fraction}")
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

fn digit(value: &Expression<'_>, min: u16, max: u16) -> Option<usize> {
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
