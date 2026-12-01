//! Locale operations whose native provider is selected by the link view.
use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_call(&mut self, call: &CallExpression<'_>) -> Result<Option<String>> {
        if let Some(result) = self.private_number_call(call)? {
            return Ok(Some(result));
        }
        if let Some(result) = self.intl_guarded_locale_compare(call)? {
            return Ok(Some(result));
        }
        if let Some(result) = self.intl_primitive_method(call)? {
            return Ok(Some(result));
        }
        if let Some(result) = self.intl_segment_containing(call)? {
            return Ok(Some(result));
        }
        if let Some(result) = self.intl_locale_transform_call(call)? {
            return Ok(Some(result));
        }
        if let Some(result) = self.intl_locale_info_call(call)? {
            return Ok(Some(result));
        }
        if let Some(result) = self.intl_fresh_service_call(call)? {
            return Ok(Some(result));
        }
        if let Some(result) = self.intl_supported_locales(call)? {
            return Ok(Some(result));
        }
        let Some(member) = unwrap(&call.callee).as_member_expression() else {
            return Ok(None);
        };
        let Some((name, optional)) = self.intl_named_member(member) else {
            return Ok(None);
        };
        if matches!(
            name,
            "Collator"
                | "DateTimeFormat"
                | "ListFormat"
                | "NumberFormat"
                | "PluralRules"
                | "RelativeTimeFormat"
        ) {
            if self.intl_global_observable() || optional || iterators::has_spread(&call.arguments) {
                return unsupported(
                    call.span,
                    &format!("Intl.{name} with an observable lookup or spread"),
                );
            }
            let callee = self.intl_formatter_value(name);
            let args = self.call_arguments(&call.arguments)?;
            return Ok(Some(self.checked_object_op(format!(
                "dyn.call {callee}({})",
                args.join(", ")
            ))));
        }
        if name != "getCanonicalLocales" {
            return unsupported(member.span(), &format!("Intl.{name}"));
        }
        if self.intl_lookup_observable() || optional || iterators::has_spread(&call.arguments) {
            return unsupported(
                call.span,
                "Intl.getCanonicalLocales with an observable Intl lookup",
            );
        }
        let arguments = self.call_arguments(&call.arguments)?;
        let locales = arguments
            .into_iter()
            .next()
            .unwrap_or_else(|| self.undefined());
        Ok(Some(self.checked_object_op(format!(
            "dyn.intl.canonicalize_locales {locales}"
        ))))
    }

    fn intl_supported_locales(&mut self, call: &CallExpression<'_>) -> Result<Option<String>> {
        let Some(method) = unwrap(&call.callee).as_member_expression() else {
            return Ok(None);
        };
        let (name, optional) = match method {
            MemberExpression::StaticMemberExpression(member) => {
                (member.property.name.as_str(), member.optional)
            }
            MemberExpression::ComputedMemberExpression(member) => {
                let Expression::StringLiteral(key) = unwrap(&member.expression) else {
                    return Ok(None);
                };
                (key.value.as_str().unwrap_or_default(), member.optional)
            }
            MemberExpression::PrivateFieldExpression(_) => return Ok(None),
        };
        if name != "supportedLocalesOf" {
            return Ok(None);
        }
        let Some(factory) = unwrap(method.object()).as_member_expression() else {
            return Ok(None);
        };
        let Some((service, optional_factory)) = self.intl_named_member(factory) else {
            return Ok(None);
        };
        let profile = match service {
            "NumberFormat" if self.intl_lookup_observable() => return Ok(None),
            "NumberFormat" => "number",
            "Collator" | "ListFormat" | "RelativeTimeFormat" => return Ok(None),
            "DateTimeFormat" if self.intl_lookup_observable() => return Ok(None),
            "DateTimeFormat" => "date",
            "PluralRules" if self.intl_lookup_observable() => return Ok(None),
            "PluralRules" => "plural",
            _ => return unsupported(method.span(), &format!("Intl.{service}.supportedLocalesOf")),
        };
        if self.intl_lookup_observable()
            || optional
            || optional_factory
            || call.optional
            || iterators::has_spread(&call.arguments)
        {
            return unsupported(
                method.span(),
                &format!("Intl.{service}.supportedLocalesOf with an observable Intl lookup"),
            );
        }
        let mut arguments = self.call_arguments(&call.arguments)?.into_iter();
        let locales = arguments.next().unwrap_or_else(|| self.undefined());
        let options = arguments.next().unwrap_or_else(|| self.undefined());
        Ok(Some(self.checked_object_op(format!(
            "dyn.intl.supported_locales {locales}, {options}, \"{profile}\""
        ))))
    }

    pub(super) fn intl_named_member<'a>(
        &self,
        member: &'a MemberExpression<'_>,
    ) -> Option<(&'a str, bool)> {
        let (object, name, optional) = match member {
            MemberExpression::StaticMemberExpression(member) => (
                &member.object,
                member.property.name.as_str(),
                member.optional,
            ),
            MemberExpression::ComputedMemberExpression(member) => {
                let Expression::StringLiteral(name) = unwrap(&member.expression) else {
                    return None;
                };
                (&member.object, name.value.as_str()?, member.optional)
            }
            MemberExpression::PrivateFieldExpression(_) => return None,
        };
        let Expression::Identifier(owner) = unwrap(object) else {
            return None;
        };
        if owner.name != "Intl"
            || self.symbol(owner).is_some()
            || self.script_global(owner).is_some()
        {
            return None;
        }
        Some((name, optional))
    }

    pub(super) fn intl_function_value(
        &mut self,
        member: &MemberExpression<'_>,
    ) -> Result<Option<String>> {
        if let Some(value) = self.intl_locale_property(member)? {
            return Ok(Some(value));
        }
        let Some((name, optional)) = self.intl_named_member(member) else {
            return Ok(None);
        };
        if matches!(
            name,
            "Collator"
                | "DateTimeFormat"
                | "ListFormat"
                | "NumberFormat"
                | "PluralRules"
                | "RelativeTimeFormat"
        ) {
            if optional || self.intl_global_observable() {
                return unsupported(
                    member.span(),
                    &format!("Intl.{name} with an observable Intl lookup"),
                );
            }
            return Ok(Some(self.intl_formatter_value(name)));
        }
        if name != "getCanonicalLocales" {
            return unsupported(member.span(), &format!("Intl.{name}"));
        }
        if optional || self.intl_lookup_observable() {
            return unsupported(
                member.span(),
                "Intl.getCanonicalLocales with an observable Intl lookup",
            );
        }
        Ok(Some(self.op("dyn.intl.canonicalizer_value".to_owned())))
    }

    fn intl_formatter_value(&mut self, service: &str) -> String {
        let operation = match service {
            "Collator" => "dyn.intl.collator_value",
            "DateTimeFormat" => "dyn.intl.date_value",
            "ListFormat" => "dyn.intl.list_value",
            "NumberFormat" => "dyn.intl.number_value",
            "PluralRules" => "dyn.intl.plural_value",
            "RelativeTimeFormat" => "dyn.intl.relative_value",
            _ => unreachable!("only materializable Intl formatters are recognized"),
        };
        self.op(operation.to_owned())
    }

    fn intl_locale_property(&mut self, member: &MemberExpression<'_>) -> Result<Option<String>> {
        let Expression::NewExpression(fresh) = unwrap(member.object()) else {
            return Ok(None);
        };
        let Some(factory) = unwrap(&fresh.callee).as_member_expression() else {
            return Ok(None);
        };
        let Some(("Locale", false)) = self.intl_named_member(factory) else {
            return Ok(None);
        };
        let key = match member {
            MemberExpression::StaticMemberExpression(member) if !member.optional => {
                member.property.name.as_str()
            }
            MemberExpression::ComputedMemberExpression(member) if !member.optional => {
                let Expression::StringLiteral(key) = unwrap(&member.expression) else {
                    return Ok(None);
                };
                let Some(key) = key.value.as_str() else {
                    return Ok(None);
                };
                key
            }
            _ => return Ok(None),
        };
        // These IDs match enum tsllvm_locale_property in the native provider.
        let property = match key {
            "baseName" => 0,
            "language" => 1,
            "script" => 2,
            "region" => 3,
            "calendar" => 4,
            "caseFirst" => 5,
            "collation" => 6,
            "firstDayOfWeek" => 7,
            "hourCycle" => 8,
            "numeric" => 9,
            "numberingSystem" => 10,
            _ => return Ok(None),
        };
        if self.intl_lookup_observable() || iterators::has_spread(&fresh.arguments) {
            return unsupported(member.span(), &format!("Intl.Locale.prototype.{key}"));
        }
        let tag = self.intl_locale_tag(&fresh.arguments, false)?;
        Ok(Some(self.checked_object_op(format!(
            "dyn.intl.locale_property {tag}, {property}"
        ))))
    }

    pub(super) fn intl_lookup_observable(&self) -> bool {
        self.observes_realm || self.intl_dynamic_source()
    }

    pub(super) fn intl_dynamic_source(&self) -> bool {
        self.m.has_eval
            || self.m.has_dynamic_constructor
            || self.m.eval_entry.is_some()
            || self
                .m
                .linked
                .is_some_and(|link| link.graph.references_eval())
    }

    fn intl_segment_containing(&mut self, call: &CallExpression<'_>) -> Result<Option<String>> {
        let Expression::StaticMemberExpression(containing) = unwrap(&call.callee) else {
            return Ok(None);
        };
        let Expression::CallExpression(segment_call) = unwrap(&containing.object) else {
            return Ok(None);
        };
        let Expression::StaticMemberExpression(segment) = unwrap(&segment_call.callee) else {
            return Ok(None);
        };
        let Expression::NewExpression(fresh) = unwrap(&segment.object) else {
            return Ok(None);
        };
        let Expression::StaticMemberExpression(factory) = unwrap(&fresh.callee) else {
            return Ok(None);
        };
        let Expression::Identifier(owner) = unwrap(&factory.object) else {
            return Ok(None);
        };
        if owner.name != "Intl"
            || self.symbol(owner).is_some()
            || self.script_global(owner).is_some()
            || factory.property.name != "Segmenter"
            || segment.property.name != "segment"
            || containing.property.name != "containing"
        {
            return Ok(None);
        }
        if self.intl_lookup_observable()
            || call.optional
            || containing.optional
            || segment_call.optional
            || segment.optional
            || factory.optional
            || iterators::has_spread(&segment_call.arguments)
            || iterators::has_spread(&call.arguments)
        {
            return unsupported(call.span, "Intl.Segmenter with an observable Intl lookup");
        }
        if !fresh
            .arguments
            .first()
            .is_some_and(|locale| default_en_us(std::slice::from_ref(locale)))
            || iterators::has_spread(&fresh.arguments)
        {
            return unsupported(
                factory.span,
                "Intl.Segmenter except the direct en-US containing call",
            );
        }
        let granularity = if fresh.arguments.len() == 1 {
            self.number(0.0)
        } else {
            let options = self
                .call_arguments(&fresh.arguments)?
                .into_iter()
                .nth(1)
                .unwrap();
            self.checked_object_op(format!("dyn.intl.segment_options {options}"))
        };
        let mut arguments = self.call_arguments(&segment_call.arguments)?.into_iter();
        let input = arguments.next().unwrap_or_else(|| self.undefined());
        let text = self.checked_object_op(format!("dyn.intl.to_string {input}"));
        let mut arguments = self.call_arguments(&call.arguments)?.into_iter();
        let index = arguments.next().unwrap_or_else(|| self.undefined());
        let result = self.checked_object_op(format!(
            "dyn.intl.segment_containing_en_us {granularity}, {text}, {index}"
        ));
        Ok(Some(result))
    }

    fn intl_fresh_service_call(&mut self, call: &CallExpression<'_>) -> Result<Option<String>> {
        let Expression::StaticMemberExpression(method) = unwrap(&call.callee) else {
            return Ok(None);
        };
        let (factory, arguments, construct) = match unwrap(&method.object) {
            Expression::NewExpression(factory) => (&factory.callee, &factory.arguments, true),
            Expression::CallExpression(factory) if !factory.optional => {
                (&factory.callee, &factory.arguments, false)
            }
            _ => return Ok(None),
        };
        let Expression::StaticMemberExpression(factory) = unwrap(factory) else {
            return Ok(None);
        };
        let Expression::Identifier(owner) = unwrap(&factory.object) else {
            return Ok(None);
        };
        if owner.name != "Intl"
            || self.symbol(owner).is_some()
            || self.script_global(owner).is_some()
        {
            return Ok(None);
        }
        let service = factory.property.name.as_str();
        if service == "DateTimeFormat"
            && (self.intl_global_observable() || self.intl_prototype_observable())
        {
            return Ok(None);
        }
        if matches!(
            service,
            "Collator" | "ListFormat" | "NumberFormat" | "PluralRules" | "RelativeTimeFormat"
        ) && (self.intl_prototype_observable()
            || (service != "Collator" && self.intl_lookup_observable()))
        {
            return Ok(None);
        }
        let (operation, binary) = match (service, method.property.name.as_str()) {
            ("NumberFormat", "format" | "formatToParts" | "formatRange" | "formatRangeToParts") => {
                ("dyn.intl.number_en_us", false)
            }
            ("Collator", "compare") => ("dyn.intl.collator_en_us", true),
            (
                "DateTimeFormat",
                "format" | "formatToParts" | "formatRange" | "formatRangeToParts",
            ) => ("dyn.intl.date_en_us", false),
            ("PluralRules", "select" | "selectRange") if construct => {
                ("dyn.intl.plural_en_us", false)
            }
            ("RelativeTimeFormat", "format" | "formatToParts") if construct => {
                ("dyn.intl.relative_en_us", true)
            }
            ("Locale", "toString") if construct => ("dyn.intl.locale_to_string", false),
            ("ListFormat", "format" | "formatToParts") if construct => {
                ("dyn.intl.list_en_us", false)
            }
            ("DisplayNames", "of") if construct => ("dyn.intl.display_name_en_us", false),
            _ => return Ok(None),
        };
        let observes_lookup = service != "DateTimeFormat" && self.intl_lookup_observable();
        if observes_lookup
            || method.optional
            || factory.optional
            || iterators::has_spread(&call.arguments)
        {
            return unsupported(
                call.span,
                &format!("Intl.{service} with an observable Intl lookup"),
            );
        }
        if service == "Locale" {
            if iterators::has_spread(arguments) {
                return unsupported(factory.span, "Intl.Locale constructor spread");
            }
            let result = self.intl_locale_tag(arguments, true)?;
            self.call_arguments(&call.arguments)?;
            return Ok(Some(result));
        }
        if service == "ListFormat" {
            return self.intl_list_format(call, factory.span, arguments, method);
        }
        if service == "NumberFormat" {
            if matches!(
                method.property.name.as_str(),
                "formatRange" | "formatRangeToParts"
            ) {
                return self.intl_number_range(
                    call,
                    factory.span,
                    arguments,
                    method.property.name == "formatRangeToParts",
                );
            }
            return self.intl_number_format(
                call,
                factory.span,
                arguments,
                method.property.name == "formatToParts",
            );
        }
        if service == "RelativeTimeFormat" {
            return self.intl_relative_format(
                call,
                factory.span,
                arguments,
                method.property.name == "formatToParts",
            );
        }
        if service == "PluralRules"
            && (method.property.name == "selectRange"
                || (!default_en_us(arguments)
                    && !(matches!(arguments.as_slice(),
                [locale, Argument::ObjectExpression(options)]
                    if default_en_us(std::slice::from_ref(locale))
                        && intl_plural::plural_options(options).is_some())
                        && !self.intl_prototype_observable())))
        {
            return self.intl_plural_at_locale(
                call,
                factory.span,
                arguments,
                method.property.name == "selectRange",
            );
        }
        if service == "DateTimeFormat" && method.property.name == "formatToParts" {
            if iterators::has_spread(arguments) {
                return unsupported(factory.span, "Intl.DateTimeFormat constructor spread");
            }
            return self.intl_date_format_runtime(call, arguments, true);
        }
        if service == "DateTimeFormat"
            && matches!(
                method.property.name.as_str(),
                "formatRange" | "formatRangeToParts"
            )
        {
            if iterators::has_spread(arguments) {
                return unsupported(factory.span, "Intl.DateTimeFormat constructor spread");
            }
            return self.intl_date_range_runtime(
                call,
                arguments,
                method.property.name == "formatRangeToParts",
            );
        }
        if service == "DateTimeFormat"
            && arguments.len() > 1
            && !iterators::has_spread(arguments)
            && !(matches!(arguments.as_slice(),
                [locale, Argument::ObjectExpression(options)]
                    if default_en_us(std::slice::from_ref(locale))
                        && intl_date::date_options(options, intl_date::DateDefaults::Formatter).is_some())
                && !self.intl_prototype_observable())
        {
            return self.intl_date_format_runtime(call, arguments, false);
        }
        if service == "DisplayNames" {
            if !arguments
                .first()
                .is_some_and(|locale| default_en_us(std::slice::from_ref(locale)))
                || iterators::has_spread(arguments)
            {
                return unsupported(
                    factory.span,
                    "Intl.DisplayNames except the direct en-US of call",
                );
            }
            let mut options = self.call_arguments(arguments)?.into_iter().skip(1);
            let options = options.next().unwrap_or_else(|| self.undefined());
            let resolved = self.checked_object_op(format!("dyn.intl.display_options {options}"));
            let mut arguments = self.call_arguments(&call.arguments)?.into_iter();
            let code = arguments.next().unwrap_or_else(|| self.undefined());
            return Ok(Some(
                self.checked_object_op(format!("{operation} {resolved}, {code}")),
            ));
        }
        if service == "Collator"
            && arguments.len() > 1
            && !iterators::has_spread(arguments)
            && !(matches!(arguments.as_slice(), [locale, Argument::ObjectExpression(options)]
                if default_en_us(std::slice::from_ref(locale))
                    && intl_collator::collator_attributes(options).is_some())
                && !self.intl_prototype_observable())
        {
            let args = self.call_arguments(arguments)?;
            let resolved = self.resolve_collator_options(&args[0], &args[1], false);
            let mut args = self.call_arguments(&call.arguments)?.into_iter();
            let left = args.next().unwrap_or_else(|| self.undefined());
            let right = args.next().unwrap_or_else(|| self.undefined());
            return Ok(Some(self.checked_object_op(format!(
                "dyn.intl.collator_at_locale {resolved}, {left}, {right}"
            ))));
        }
        if matches!(service, "Collator" | "DateTimeFormat")
            && arguments.len() <= 1
            && !default_en_us(arguments)
            && !iterators::has_spread(arguments)
        {
            let mut locales = self.call_arguments(arguments)?.into_iter();
            let locales = locales.next().unwrap_or_else(|| self.undefined());
            let resolved = match service {
                "Collator" => self.resolve_collator_locale(&locales),
                _ => self.checked_object_op(format!("dyn.intl.resolve_locale {locales}, \"date\"")),
            };
            let mut values = self.call_arguments(&call.arguments)?.into_iter();
            let value = values.next().unwrap_or_else(|| self.undefined());
            let op = match service {
                "Collator" => {
                    let right = values.next().unwrap_or_else(|| self.undefined());
                    format!("dyn.intl.collator_at_locale {resolved}, {value}, {right}")
                }
                _ => format!("dyn.intl.date_at_locale {resolved}, {value}"),
            };
            return Ok(Some(self.checked_object_op(op)));
        }
        let mut prime_default_zone = service == "DateTimeFormat";
        let mut zone_operand = String::new();
        let attributes = match arguments.as_slice() {
            _ if default_en_us(arguments) => String::new(),
            [locale, Argument::ObjectExpression(options)]
                if service == "Collator"
                    && default_en_us(std::slice::from_ref(locale))
                    && !self.intl_prototype_observable() =>
            {
                let Some(attributes) = intl_collator::collator_attributes(options) else {
                    return unsupported(factory.span, "Intl.Collator constructor options");
                };
                attributes
            }
            [locale, Argument::ObjectExpression(options)]
                if service == "DateTimeFormat"
                    && default_en_us(std::slice::from_ref(locale))
                    && !self.intl_prototype_observable() =>
            {
                let Some((pattern, zone)) =
                    intl_date::date_options(options, intl_date::DateDefaults::Formatter)
                else {
                    return unsupported(factory.span, "Intl.DateTimeFormat constructor options");
                };
                prime_default_zone = matches!(zone, intl_date::DateZone::Host);
                let attributes = match zone {
                    intl_date::DateZone::Utc => ", utc",
                    intl_date::DateZone::Named(text) => {
                        let zone = self.string(text);
                        let resolved = self.checked_object_op(format!("dyn.intl.date_zone {zone}"));
                        zone_operand = format!(" zone {resolved}");
                        ""
                    }
                    intl_date::DateZone::Host => "",
                };
                pattern.attributes(attributes)
            }
            [locale, Argument::ObjectExpression(options)]
                if service == "PluralRules"
                    && default_en_us(std::slice::from_ref(locale))
                    && !self.intl_prototype_observable() =>
            {
                let Some((skeleton, ordinal)) = intl_plural::plural_options(options) else {
                    return unsupported(factory.span, "Intl.PluralRules constructor options");
                };
                let rule = if ordinal { ", ordinal" } else { "" };
                format!(" {{skeleton = {}{rule}}}", mlir_str(skeleton.as_bytes()))
            }
            _ => {
                return unsupported(
                    factory.span,
                    &format!("Intl.{service} except the supported immediate en-US call"),
                );
            }
        };
        if prime_default_zone {
            self.checked_object_op("dyn.intl.date_prepare".to_owned());
        }
        let mut arguments = self.call_arguments(&call.arguments)?.into_iter();
        let left = arguments.next().unwrap_or_else(|| self.undefined());
        let operands = if binary {
            let right = arguments.next().unwrap_or_else(|| self.undefined());
            format!("{left}, {right}")
        } else {
            left
        };
        Ok(Some(self.checked_object_op(format!(
            "{operation} {operands}{zone_operand}{attributes}"
        ))))
    }

    pub(super) fn resolve_number_locale(&mut self, locales: &str) -> String {
        self.checked_object_op(format!("dyn.intl.resolve_locale {locales}, \"number\""))
    }

    pub(super) fn resolve_collator_locale(&mut self, locales: &str) -> String {
        self.checked_object_op(format!("dyn.intl.resolve_locale {locales}, \"collator\""))
    }
}

pub(super) fn default_en_us(arguments: &[Argument<'_>]) -> bool {
    matches!(arguments, [Argument::StringLiteral(locale)]
        if locale.value.as_str().is_some_and(|tag| tag.eq_ignore_ascii_case("en-US")))
}

pub(super) fn literal_option<'a, 'ast>(
    property: &'a ObjectPropertyKind<'ast>,
) -> Option<(&'a str, &'a Expression<'ast>)> {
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
    Some((key, unwrap(&property.value)))
}
