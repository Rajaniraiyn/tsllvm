//! Compile immediate ListFormat calls without materializing the formatter.
use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_list_format(
        &mut self,
        call: &CallExpression<'_>,
        constructor: Span,
        arguments: &[Argument<'_>],
        method: &StaticMemberExpression<'_>,
    ) -> Result<Option<String>> {
        if iterators::has_spread(arguments) {
            return unsupported(constructor, "Intl.ListFormat constructor spread");
        }
        let fixed = arguments
            .first()
            .is_some_and(|locale| intl::default_en_us(std::slice::from_ref(locale)));
        let mut constructor_args = self.call_arguments(arguments)?.into_iter();
        let locales = constructor_args.next().unwrap_or_else(|| self.undefined());
        let options = constructor_args.next();
        let operation = if fixed {
            let options = match options {
                Some(options) => self.checked_object_op(format!("dyn.intl.list_options {options}")),
                None => self.number(0.0),
            };
            format!("dyn.intl.list_en_us {options}")
        } else {
            let options = options.unwrap_or_else(|| self.undefined());
            let locale = self
                .checked_object_op(format!("dyn.intl.list_resolve_locale {locales}, {options}"));
            let style = self.checked_object_op(format!("dyn.intl.list_style {options}"));
            format!("dyn.intl.list_at_locale {locale}, {style}")
        };
        let mut values = self.call_arguments(&call.arguments)?.into_iter();
        let iterable = values.next().unwrap_or_else(|| self.undefined());
        let parts = if method.property.name == "formatToParts" {
            " {parts}"
        } else {
            ""
        };
        Ok(Some(self.checked_object_op(format!(
            "{operation}, {iterable}{parts}"
        ))))
    }
}
