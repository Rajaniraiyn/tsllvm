//! Conservative source checks for eliding primitive-prototype method reads.

use super::*;

impl FnGen<'_, '_, '_> {
    pub(in crate::codegen) fn intl_namespace_typeof(
        &mut self,
        id: &IdentifierReference<'_>,
    ) -> Result<Option<String>> {
        if id.name != "Intl" || self.symbol(id).is_some() || self.script_global(id).is_some() {
            return Ok(None);
        }
        if self.intl_global_observable() {
            return unsupported(id.span, "typeof Intl with an observable Intl lookup");
        }
        Ok(Some(self.string(b"object")))
    }

    pub(in crate::codegen) fn check_intl_namespace_reference(
        &self,
        member: &MemberExpression<'_>,
    ) -> Result<()> {
        if let Some((object, key, _)) = intl_literal_member(member)
            && let Some(owner) = intl_realm_owner(object, key)
            && self.symbol(owner).is_none()
            && self.script_global(owner).is_none()
        {
            return unsupported(member.span(), "the Intl namespace object");
        }
        Ok(())
    }

    pub(super) fn intl_global_observable(&self) -> bool {
        self.intl_dynamic_source()
            || self.m.observes_intl_global
            || self.m.linked.is_some_and(|linked| {
                linked.graph.observes_intl_global() || !linked.graph.ffi_link_paths.is_empty()
            })
    }

    pub(super) fn intl_prototype_observable(&self) -> bool {
        self.intl_dynamic_source()
            || self.m.test262_host
            || self.m.observes_primitive_prototypes
            || self.m.linked.is_some_and(|linked| {
                linked.graph.observes_primitive_prototypes()
                    || !linked.graph.ffi_link_paths.is_empty()
            })
    }

    pub(super) fn intl_primitive_method(
        &mut self,
        call: &CallExpression<'_>,
    ) -> Result<Option<String>> {
        let Expression::StaticMemberExpression(member) = unwrap(&call.callee) else {
            return Ok(None);
        };
        let receiver = unwrap(&member.object);
        let (construct, operation, locale_position, date_mode) =
            match (member.property.name.as_str(), receiver) {
                (
                    "localeCompare",
                    Expression::StringLiteral(_) | Expression::TemplateLiteral(_),
                ) => (
                    "String.prototype.localeCompare",
                    dyn_op_name!(IntlCollatorEnUS),
                    1,
                    None,
                ),
                ("toLocaleString", Expression::BigIntLiteral(_)) => (
                    "BigInt.prototype.toLocaleString",
                    dyn_op_name!(IntlNumberEnUS),
                    0,
                    None,
                ),
                ("toLocaleString", _) if literal_number(receiver) => (
                    "Number.prototype.toLocaleString",
                    dyn_op_name!(IntlNumberEnUS),
                    0,
                    None,
                ),
                (method, Expression::NewExpression(new))
                    if matches!(unwrap(&new.callee), Expression::Identifier(date)
                        if date.name == "Date" && self.symbol(date).is_none()
                            && self.script_global(date).is_none()) =>
                {
                    let (name, mode) = match method {
                        "toLocaleString" => ("Date.prototype.toLocaleString", 0),
                        "toLocaleDateString" => ("Date.prototype.toLocaleDateString", 1),
                        "toLocaleTimeString" => ("Date.prototype.toLocaleTimeString", 2),
                        _ => return Ok(None),
                    };
                    (name, dyn_op_name!(IntlDateMethodEnUS), 0, Some(mode))
                }
                _ => return Ok(None),
            };
        if self.intl_prototype_observable()
            || member.optional
            || call.optional
            || has_spread(&call.arguments)
        {
            return Ok(None);
        }
        if let Some(mode) = date_mode
            && let [locale, Argument::ObjectExpression(options), ..] = call.arguments.as_slice()
            && en_us_locale(locale)
            && !has_spread(&call.arguments)
        {
            let defaults = match mode {
                0 => date::DateDefaults::All,
                1 => date::DateDefaults::Date,
                2 => date::DateDefaults::Time,
                _ => unreachable!("only Date locale methods assign a defaults mode"),
            };
            return self
                .intl_date_method_with_options(call, &member.object, options, defaults)
                .map(Some);
        }
        if let Some(mode) = date_mode
            && call.arguments.len() >= 2
            && !has_spread(&call.arguments)
        {
            return self
                .intl_date_method_runtime(call, &member.object, mode)
                .map(Some);
        }
        if let Some(mode) = date_mode
            && call.arguments.len() <= 1
            && !default_en_us(&call.arguments)
            && !has_spread(&call.arguments)
        {
            let receiver = self.expr(&member.object)?;
            let (locales, _) = self.intl_locale_options(&call.arguments)?;
            return Ok(Some(self.checked_object_op(format!(
                "{dyn_op_intl_date_method_at_locale} {receiver}, {locales}, {mode}",
                dyn_op_intl_date_method_at_locale = crate::dyn_ops::DynOp::IntlDateMethodAtLocale
            ))));
        }
        if operation == dyn_op_name!(IntlNumberEnUS)
            && let [locale, Argument::ObjectExpression(options)] = call.arguments.as_slice()
            && !has_spread(&call.arguments)
            && let Some(skeleton) = number::number_skeleton(options)
        {
            let receiver = self.expr(&member.object)?;
            let attributes = number::skeleton_attribute(&skeleton);
            let op = if en_us_locale(locale) {
                format!("{operation} {receiver}{attributes}")
            } else {
                let locales = self.intl_locale_only(&call.arguments)?;
                let resolved = self.resolve_number_locale(&locales);
                format!(
                    "{dyn_op_intl_number_at_locale} {resolved}, {receiver}{attributes}",
                    dyn_op_intl_number_at_locale = crate::dyn_ops::DynOp::IntlNumberAtLocale
                )
            };
            return Ok(Some(self.checked_object_op(op)));
        }
        if operation == dyn_op_name!(IntlNumberEnUS)
            && call.arguments.len() >= 2
            && !has_spread(&call.arguments)
        {
            let receiver = self.expr(&member.object)?;
            let (locale, skeleton, _) =
                self.configure_intl_number(&call.arguments, construct, false)?;
            return Ok(Some(
                self.configured_intl_number(&locale, &skeleton, &receiver, false),
            ));
        }
        if operation == dyn_op_name!(IntlNumberEnUS)
            && call.arguments.len() <= 1
            && !default_en_us(&call.arguments)
            && !has_spread(&call.arguments)
        {
            let receiver = self.expr(&member.object)?;
            let (locales, _) = self.intl_locale_options(&call.arguments)?;
            let resolved = self.resolve_number_locale(&locales);
            return Ok(Some(self.checked_object_op(format!(
                "{dyn_op_intl_number_at_locale} {resolved}, {receiver}",
                dyn_op_intl_number_at_locale = crate::dyn_ops::DynOp::IntlNumberAtLocale
            ))));
        }
        if operation == dyn_op_name!(IntlCollatorEnUS)
            && call.arguments.len() <= 2
            && !default_en_us(call.arguments.get(1..).unwrap_or_default())
            && !has_spread(&call.arguments)
        {
            let receiver = self.expr(&member.object)?;
            let mut arguments = self.call_arguments(&call.arguments)?.into_iter();
            let right = arguments.next().unwrap_or_else(|| self.undefined());
            let (locales, _) = self.take_intl_locale_options(arguments);
            let right = self.unary(UnOp::ToString, &right);
            let resolved = self.resolve_collator_locale(&locales);
            return Ok(Some(self.checked_object_op(format!(
                "{dyn_op_intl_collator_at_locale} {resolved}, {receiver}, {right}",
                dyn_op_intl_collator_at_locale = crate::dyn_ops::DynOp::IntlCollatorAtLocale
            ))));
        }
        if operation == dyn_op_name!(IntlCollatorEnUS)
            && let [_, locale, Argument::ObjectExpression(options)] = call.arguments.as_slice()
            && en_us_locale(locale)
            && !has_spread(&call.arguments)
            && let Some(attributes) = collator::collator_attributes(options)
        {
            let receiver = self.expr(&member.object)?;
            let arguments = self.call_arguments(&call.arguments[..1])?;
            return Ok(Some(self.checked_object_op(format!(
                "{operation} {receiver}, {}{attributes}",
                arguments[0]
            ))));
        }
        if operation == dyn_op_name!(IntlCollatorEnUS)
            && call.arguments.len() > 2
            && !has_spread(&call.arguments)
        {
            let receiver = self.expr(&member.object)?;
            let mut arguments = self.call_arguments(&call.arguments)?.into_iter();
            let right = arguments.next().expect("comparison argument");
            let right = self.unary(UnOp::ToString, &right);
            let (locales, options) = self.take_intl_locale_options(arguments);
            let options = self.intl_options_or_undefined(options);
            let resolved = self.resolve_collator_options(&locales, &options, true);
            return Ok(Some(self.checked_object_op(format!(
                "{dyn_op_intl_collator_at_locale} {resolved}, {receiver}, {right}",
                dyn_op_intl_collator_at_locale = crate::dyn_ops::DynOp::IntlCollatorAtLocale
            ))));
        }
        if !default_en_us(call.arguments.get(locale_position..).unwrap_or_default())
            || has_spread(&call.arguments)
        {
            return unsupported(
                call.span,
                &format!("{construct} except the direct default en-US call"),
            );
        }
        let receiver = self.expr(&member.object)?;
        let arguments = self.call_arguments(&call.arguments)?;
        let operands = if let Some(mode) = date_mode {
            format!("{receiver}, {mode}")
        } else if locale_position == 1 {
            format!("{receiver}, {}", arguments[0])
        } else {
            receiver
        };
        Ok(Some(
            self.checked_object_op(format!("{operation} {operands}")),
        ))
    }
}

fn literal_number(expression: &Expression<'_>) -> bool {
    matches!(expression, Expression::NumericLiteral(_))
        || matches!(expression, Expression::UnaryExpression(unary)
            if matches!(unary.operator, UnaryOperator::UnaryPlus | UnaryOperator::UnaryNegation)
                && matches!(unwrap(&unary.argument), Expression::NumericLiteral(_)))
}
