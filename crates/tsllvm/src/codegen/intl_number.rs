//! NumberFormat skeletons for unobservable literal constructor options.
use super::*;
use intl_digits::{IntlDigits, option_text};

pub(super) fn skeleton_attribute(skeleton: &str) -> String {
    number_attributes(Some(skeleton), false)
}

pub(super) fn number_attributes(skeleton: Option<&str>, parts: bool) -> String {
    match (skeleton, parts) {
        (Some(skeleton), true) => {
            format!(" {{skeleton = {}, parts}}", mlir_str(skeleton.as_bytes()))
        }
        (Some(skeleton), false) => format!(" {{skeleton = {}}}", mlir_str(skeleton.as_bytes())),
        (None, true) => " {parts}".to_owned(),
        (None, false) => String::new(),
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_number_format(
        &mut self,
        call: &CallExpression<'_>,
        constructor: Span,
        arguments: &[Argument<'_>],
        parts: bool,
    ) -> Result<Option<String>> {
        if iterators::has_spread(arguments) {
            return unsupported(constructor, "Intl.NumberFormat constructor spread");
        }
        let skeleton = match arguments.get(1) {
            Some(Argument::ObjectExpression(options)) if !self.intl_prototype_observable() => {
                number_skeleton(options)
            }
            _ => None,
        };
        if arguments.len() > 2 || (arguments.len() == 2 && skeleton.is_none()) {
            let (locale, skeleton, _) =
                self.configure_intl_number(arguments, "Intl.NumberFormat", false)?;
            let mut values = self.call_arguments(&call.arguments)?.into_iter();
            let value = values.next().unwrap_or_else(|| self.undefined());
            return Ok(Some(
                self.configured_intl_number(&locale, &skeleton, &value, parts),
            ));
        }
        let operation = if arguments
            .first()
            .is_some_and(|locale| intl::default_en_us(std::slice::from_ref(locale)))
        {
            "dyn.intl.number_en_us".to_owned()
        } else {
            let locale_args = arguments.get(..1).unwrap_or_default();
            let mut locales = self.call_arguments(locale_args)?.into_iter();
            let locales = locales.next().unwrap_or_else(|| self.undefined());
            let locale = self.resolve_number_locale(&locales);
            format!("dyn.intl.number_at_locale {locale},")
        };
        let mut values = self.call_arguments(&call.arguments)?.into_iter();
        let value = values.next().unwrap_or_else(|| self.undefined());
        let attributes = number_attributes(skeleton.as_deref(), parts);
        Ok(Some(self.checked_object_op(format!(
            "{operation} {value}{attributes}"
        ))))
    }

    pub(super) fn configure_intl_number(
        &mut self,
        arguments: &[Argument<'_>],
        service: &str,
        retain_public_locale: bool,
    ) -> Result<(String, String, String)> {
        let mut arguments = self.call_arguments(arguments)?.into_iter();
        let locales = arguments.next().unwrap_or_else(|| self.undefined());
        let options = arguments.next().unwrap_or_else(|| self.undefined());
        let locale = self.val();
        let skeleton = self.val();
        let public = self.val();
        let retain = if retain_public_locale {
            ", retain_public_locale"
        } else {
            ""
        };
        let service = mlir_str(service.as_bytes());
        self.line(format!(
            "{locale}, {skeleton}, {public} = dyn.intl.number_configure {locales}, {options} {{service = {service}{retain}}}"
        ));
        self.check_builtin_exception(&locale);
        Ok((locale, skeleton, public))
    }

    pub(super) fn intl_number_range(
        &mut self,
        call: &CallExpression<'_>,
        constructor: Span,
        arguments: &[Argument<'_>],
        parts: bool,
    ) -> Result<Option<String>> {
        if iterators::has_spread(arguments) {
            return unsupported(constructor, "Intl.NumberFormat constructor spread");
        }
        let (locale, skeleton, public) =
            self.configure_intl_number(arguments, "Intl.NumberFormat", true)?;
        let mut values = self.call_arguments(&call.arguments)?.into_iter();
        let start = values.next().unwrap_or_else(|| self.undefined());
        let end = values.next().unwrap_or_else(|| self.undefined());
        let attributes = number_attributes(None, parts);
        Ok(Some(self.checked_object_op(format!(
            "dyn.intl.number_range {locale}, {public}, {skeleton}, {start}, {end}{attributes}"
        ))))
    }

    pub(super) fn configured_intl_number(
        &mut self,
        locale: &str,
        skeleton: &str,
        value: &str,
        parts: bool,
    ) -> String {
        let attributes = number_attributes(None, parts);
        self.checked_object_op(format!(
            "dyn.intl.number_configured {locale}, {skeleton}, {value}{attributes}"
        ))
    }
}

pub(super) fn number_skeleton(options: &ObjectExpression<'_>) -> Option<String> {
    let mut style = "decimal";
    let mut currency = None;
    let mut display = None;
    let mut sign = None;
    let mut unit = None;
    let mut unit_display = None;
    let mut digits = IntlDigits::default();
    let mut grouping = "";
    let mut sign_display = "auto";
    let mut notation = "standard";
    let mut compact_display = "short";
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
                    "auto" => " group-auto",
                    "true" | "false" => "",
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
            "unit" => unit = Some(value),
            "unitDisplay" => unit_display = Some(value),
            "signDisplay" => sign_display = value,
            "notation" => notation = value,
            "compactDisplay" if matches!(value, "short" | "long") => compact_display = value,
            "localeMatcher" if matches!(value, "lookup" | "best fit") => {}
            _ => return None,
        }
    }
    let compact = notation == "compact";
    let notation = match (notation, compact_display) {
        ("standard", _) => "",
        ("scientific", _) => " scientific",
        ("engineering", _) => " engineering",
        ("compact", "short") => " compact-short",
        ("compact", "long") => " compact-long",
        _ => return None,
    };
    if compact && grouping.is_empty() {
        grouping = " group-min2";
    }
    let precision = |default| {
        if compact {
            digits.compact_skeleton(default)
        } else {
            digits.skeleton(default)
        }
    };
    if style == "unit" && currency.is_none() && display.is_none() && sign.is_none() {
        let unit = unit.filter(|unit| sanctioned_unit(unit))?;
        let width = match unit_display.unwrap_or("short") {
            "short" => "",
            "narrow" => " unit-width-narrow",
            "long" => " unit-width-full-name",
            _ => return None,
        };
        // Node sets ICU's percent numerator and denominator separately.
        // Only full-name output displays the denominator for percent.
        let unit = if unit.starts_with("percent-per-") && unit_display != Some("long") {
            "percent"
        } else {
            unit
        };
        let precision = precision(3)?;
        let sign = sign_skeleton(sign_display, false)?;
        return Some(format!(
            "unit/{unit} {precision}{width}{grouping}{sign}{notation}"
        ));
    }
    if unit.is_some() || unit_display.is_some() {
        return None;
    }
    if currency.is_none() && display.is_none() && sign.is_none() {
        let (prefix, precision) = match style {
            "decimal" => ("", precision(3)?),
            "percent" => ("percent scale/100 ", precision(0)?),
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
    let precision = if notation.is_empty() {
        digits.currency_skeleton()?
    } else {
        precision(3)?
    };
    let sign = sign_skeleton(sign_display, accounting)?;
    Some(format!(
        "currency/{code} {precision}{width}{sign}{grouping}{notation}"
    ))
}

fn sanctioned_unit(unit: &str) -> bool {
    let sanctioned = |name: &str| {
        include_str!("../../../../runtime/tsllvm_intl_units.def")
            .lines()
            .filter_map(|line| line.strip_prefix("TSLLVM_INTL_UNIT(\""))
            .filter_map(|line| line.strip_suffix("\")"))
            .any(|unit| unit == name)
    };
    match unit.split_once("-per-") {
        Some((numerator, denominator)) => sanctioned(numerator) && sanctioned(denominator),
        None => sanctioned(unit),
    }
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
