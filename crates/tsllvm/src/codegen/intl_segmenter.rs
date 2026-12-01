//! Scalar Segmenter lowering for a proven immediate containing operation.
use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_segment_containing(
        &mut self,
        call: &CallExpression<'_>,
    ) -> Result<Option<String>> {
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
        if self.intl_global_observable()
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
        if iterators::has_spread(&fresh.arguments) {
            return unsupported(factory.span, "Intl.Segmenter constructor spread");
        }
        let explicit_en_us = fresh
            .arguments
            .first()
            .is_some_and(|locale| intl::default_en_us(std::slice::from_ref(locale)));
        let mut constructor_args = self.call_arguments(&fresh.arguments)?.into_iter();
        let locales = constructor_args.next().unwrap_or_else(|| self.undefined());
        let options = constructor_args.next();
        let (locale, granularity) = if explicit_en_us {
            let granularity = match options {
                Some(options) => {
                    self.checked_object_op(format!("dyn.intl.segment_options {options}"))
                }
                None => self.number(0.0),
            };
            (None, granularity)
        } else {
            let options = options.unwrap_or_else(|| self.undefined());
            let locale = self.val();
            let granularity = self.val();
            self.line(format!(
                "{locale}, {granularity} = dyn.intl.segment_configure {locales}, {options}"
            ));
            self.check_builtin_exception(&locale);
            (Some(locale), granularity)
        };
        let mut arguments = self.call_arguments(&segment_call.arguments)?.into_iter();
        let input = arguments.next().unwrap_or_else(|| self.undefined());
        let text = self.checked_object_op(format!("dyn.intl.to_string {input}"));
        let mut arguments = self.call_arguments(&call.arguments)?.into_iter();
        let index = arguments.next().unwrap_or_else(|| self.undefined());
        let containing = match locale {
            Some(locale) => {
                format!("dyn.intl.segment_containing {locale}, {granularity}, {text}, {index}")
            }
            None => format!("dyn.intl.segment_containing_en_us {granularity}, {text}, {index}"),
        };
        Ok(Some(self.checked_object_op(containing)))
    }
}
