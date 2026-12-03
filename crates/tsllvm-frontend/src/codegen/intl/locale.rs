//! Locale transformations whose resulting object is consumed immediately.
use super::*;

fn locale_values_query(method: &str) -> Option<i32> {
    Some(match method {
        "getCalendars" => 0,
        "getCollations" => 1,
        "getHourCycles" => 2,
        "getNumberingSystems" => 3,
        "getTimeZones" => 4,
        _ => return None,
    })
}

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_locale_info_call(
        &mut self,
        call: &CallExpression<'_>,
    ) -> Result<Option<String>> {
        let Expression::StaticMemberExpression(method) = unwrap(&call.callee) else {
            return Ok(None);
        };
        let name = method.property.name.as_str();
        let query = locale_values_query(name);
        if query.is_none() && !matches!(name, "getTextInfo" | "getWeekInfo") {
            return Ok(None);
        }
        let Expression::NewExpression(fresh) = unwrap(&method.object) else {
            return Ok(None);
        };
        let Some(factory) = unwrap(&fresh.callee).as_member_expression() else {
            return Ok(None);
        };
        let Some(("Locale", optional_factory)) = self.intl_named_member(factory) else {
            return Ok(None);
        };
        if self.intl_global_observable()
            || self.intl_prototype_observable()
            || optional_factory
            || method.optional
            || call.optional
            || has_spread(&fresh.arguments)
            || has_spread(&call.arguments)
        {
            return Ok(None);
        }
        let locale = self.intl_locale_tag(&fresh.arguments, true)?;
        self.call_arguments(&call.arguments)?;
        let operation = match query {
            Some(query) => format!(
                "{dyn_op_intl_locale_values} {locale}, {query}",
                dyn_op_intl_locale_values = crate::dyn_ops::DynOp::IntlLocaleValues
            ),
            None if name == "getWeekInfo" => format!(
                "{dyn_op_intl_locale_info} {locale} {{week}}",
                dyn_op_intl_locale_info = crate::dyn_ops::DynOp::IntlLocaleInfo
            ),
            None => format!(
                "{dyn_op_intl_locale_info} {locale}",
                dyn_op_intl_locale_info = crate::dyn_ops::DynOp::IntlLocaleInfo
            ),
        };
        Ok(Some(self.checked_object_op(operation)))
    }

    pub(super) fn intl_locale_tag(
        &mut self,
        arguments: &[Argument<'_>],
        canonical: bool,
    ) -> Result<String> {
        let (tag, options) = self.intl_locale_options(arguments)?;
        Ok(match options {
            Some(options) => self.checked_object_op(format!(
                "{dyn_op_intl_locale_configure} {tag}, {options}",
                dyn_op_intl_locale_configure = crate::dyn_ops::DynOp::IntlLocaleConfigure
            )),
            None if canonical => self.checked_object_op(format!(
                "{dyn_op_intl_locale_to_string} {tag}",
                dyn_op_intl_locale_to_string = crate::dyn_ops::DynOp::IntlLocaleToString
            )),
            None => tag,
        })
    }

    pub(super) fn intl_locale_transform_call(
        &mut self,
        call: &CallExpression<'_>,
    ) -> Result<Option<String>> {
        let Expression::StaticMemberExpression(serialize) = unwrap(&call.callee) else {
            return Ok(None);
        };
        if serialize.property.name != "toString" {
            return Ok(None);
        }
        let Expression::CallExpression(transform) = unwrap(&serialize.object) else {
            return Ok(None);
        };
        let Expression::StaticMemberExpression(method) = unwrap(&transform.callee) else {
            return Ok(None);
        };
        let maximize = match method.property.name.as_str() {
            "maximize" => 1,
            "minimize" => 0,
            _ => return Ok(None),
        };
        let Expression::NewExpression(fresh) = unwrap(&method.object) else {
            return Ok(None);
        };
        let Some(factory) = unwrap(&fresh.callee).as_member_expression() else {
            return Ok(None);
        };
        let Some(("Locale", optional_factory)) = self.intl_named_member(factory) else {
            return Ok(None);
        };
        if self.intl_global_observable()
            || self.intl_prototype_observable()
            || optional_factory
            || serialize.optional
            || method.optional
            || transform.optional
            || call.optional
            || [&fresh.arguments, &transform.arguments, &call.arguments]
                .iter()
                .any(|args| has_spread(args))
        {
            return Ok(None);
        }
        let locale = self.intl_locale_tag(&fresh.arguments, true)?;
        self.call_arguments(&transform.arguments)?;
        let result = self.checked_object_op(format!(
            "{dyn_op_intl_locale_transform} {locale}, {maximize}",
            dyn_op_intl_locale_transform = crate::dyn_ops::DynOp::IntlLocaleTransform
        ));
        self.call_arguments(&call.arguments)?;
        Ok(Some(result))
    }
}
