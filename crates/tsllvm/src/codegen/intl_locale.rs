//! Locale transformations whose resulting object is consumed immediately.
use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_locale_info_call(
        &mut self,
        call: &CallExpression<'_>,
    ) -> Result<Option<String>> {
        let Expression::StaticMemberExpression(method) = unwrap(&call.callee) else {
            return Ok(None);
        };
        let attributes = match method.property.name.as_str() {
            "getTextInfo" => "",
            "getWeekInfo" => " {week}",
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
        if self.intl_lookup_observable()
            || optional_factory
            || method.optional
            || call.optional
            || iterators::has_spread(&fresh.arguments)
            || iterators::has_spread(&call.arguments)
        {
            return unsupported(
                call.span,
                &format!("Intl.Locale.prototype.{}", method.property.name),
            );
        }
        let locale = self.intl_locale_tag(&fresh.arguments, true)?;
        self.call_arguments(&call.arguments)?;
        Ok(Some(self.checked_object_op(format!(
            "dyn.intl.locale_info {locale}{attributes}"
        ))))
    }

    pub(super) fn intl_locale_tag(
        &mut self,
        arguments: &[Argument<'_>],
        canonical: bool,
    ) -> Result<String> {
        let mut values = self.call_arguments(arguments)?.into_iter();
        let tag = values.next().unwrap_or_else(|| self.undefined());
        Ok(match values.next() {
            Some(options) => {
                self.checked_object_op(format!("dyn.intl.locale_configure {tag}, {options}"))
            }
            None if canonical => self.checked_object_op(format!("dyn.intl.locale_to_string {tag}")),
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
        if self.intl_lookup_observable()
            || optional_factory
            || serialize.optional
            || method.optional
            || transform.optional
            || call.optional
            || [&fresh.arguments, &transform.arguments, &call.arguments]
                .iter()
                .any(|args| iterators::has_spread(args))
        {
            return unsupported(
                call.span,
                &format!("Intl.Locale.prototype.{}", method.property.name),
            );
        }
        let locale = self.intl_locale_tag(&fresh.arguments, true)?;
        self.call_arguments(&transform.arguments)?;
        let result =
            self.checked_object_op(format!("dyn.intl.locale_transform {locale}, {maximize}"));
        self.call_arguments(&call.arguments)?;
        Ok(Some(result))
    }
}
