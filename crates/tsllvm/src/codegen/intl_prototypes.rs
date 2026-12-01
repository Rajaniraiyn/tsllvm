//! Conservative source checks for eliding primitive-prototype method reads.

use oxc_ast_visit::{Visit, walk};
use oxc_syntax::scope::ScopeFlags;

use super::*;

pub(super) fn intl_realm_owner<'a, 'ast>(
    object: &'a Expression<'ast>,
    key: &str,
) -> Option<&'a IdentifierReference<'ast>> {
    let Expression::Identifier(owner) = unwrap(object) else {
        return None;
    };
    (key == "Intl" && matches!(owner.name.as_str(), "globalThis" | "global")).then_some(owner)
}

pub(crate) fn observes_intl_global(program: &Program<'_>, scope: &Scoping) -> bool {
    struct Observations<'s> {
        scope: &'s Scoping,
        observable: bool,
        strict_receiver: bool,
    }

    impl Observations<'_> {
        fn closed_qualified_access(&self, object: &Expression<'_>, name: &str) -> bool {
            if !intl::is_intl_function(name) {
                return false;
            }
            let Some((base, key, _)) = unwrap(object)
                .as_member_expression()
                .and_then(intl::intl_literal_member)
            else {
                return false;
            };
            intl_realm_owner(base, key).is_some_and(|owner| {
                owner
                    .reference_id
                    .get()
                    .is_some_and(|id| self.scope.get_reference(id).symbol_id().is_none())
            })
        }
    }

    impl<'a> Visit<'a> for Observations<'_> {
        fn visit_static_member_expression(&mut self, member: &StaticMemberExpression<'a>) {
            if !self.closed_qualified_access(&member.object, member.property.name.as_str()) {
                walk::walk_static_member_expression(self, member);
            }
        }

        fn visit_computed_member_expression(&mut self, member: &ComputedMemberExpression<'a>) {
            if let Expression::StringLiteral(name) = unwrap(&member.expression)
                && let Some(name) = name.value.as_str()
                && self.closed_qualified_access(&member.object, name)
            {
                return;
            }
            walk::walk_computed_member_expression(self, member);
        }

        fn visit_function(&mut self, function: &Function<'a>, flags: ScopeFlags) {
            let enclosing = self.strict_receiver;
            self.strict_receiver = function
                .scope_id
                .get()
                .is_some_and(|id| self.scope.scope_flags(id).is_strict_mode());
            walk::walk_function(self, function, flags);
            self.strict_receiver = enclosing;
        }

        fn visit_identifier_reference(&mut self, identifier: &IdentifierReference<'a>) {
            if let Some(id) = identifier.reference_id.get() {
                let reference = self.scope.get_reference(id);
                if reference.symbol_id().is_none() {
                    let name = identifier.name.as_str();
                    self.observable |= matches!(name, "global" | "globalThis" | "$262")
                        || (name == "Intl" && reference.is_write());
                }
            }
        }

        fn visit_this_expression(&mut self, _: &ThisExpression) {
            self.observable |= !self.strict_receiver;
        }
    }

    let mut observations = Observations {
        scope,
        observable: false,
        strict_receiver: false,
    };
    observations.visit_program(program);
    observations.observable
}

pub(crate) fn observes_primitive_prototypes(program: &Program<'_>, scope: &Scoping) -> bool {
    fn exposes_prototype(name: &str) -> bool {
        matches!(
            name,
            "__proto__" | "constructor" | "prototype" | "getPrototypeOf"
        )
    }

    struct Observations<'s>(bool, &'s Scoping);

    impl<'a> Visit<'a> for Observations<'_> {
        fn visit_static_member_expression(&mut self, member: &StaticMemberExpression<'a>) {
            self.0 |= exposes_prototype(member.property.name.as_str());
            if !self.0 {
                walk::walk_static_member_expression(self, member);
            }
        }

        fn visit_computed_member_expression(&mut self, member: &ComputedMemberExpression<'a>) {
            self.0 |= match unwrap(&member.expression) {
                Expression::NumericLiteral(_) => false,
                Expression::StringLiteral(key) => key.value.as_str().is_none_or(exposes_prototype),
                _ => true,
            };
            if !self.0 {
                walk::walk_computed_member_expression(self, member);
            }
        }

        fn visit_property_key(&mut self, key: &PropertyKey<'a>) {
            self.0 |= match key {
                PropertyKey::StaticIdentifier(identifier) => {
                    exposes_prototype(identifier.name.as_str())
                }
                PropertyKey::StaticStringLiteral(key) | PropertyKey::StringLiteral(key) => {
                    key.value.as_str().is_none_or(exposes_prototype)
                }
                PropertyKey::StaticNumericLiteral(_)
                | PropertyKey::NumericLiteral(_)
                | PropertyKey::PrivateIdentifier(_) => false,
                _ => true,
            };
        }

        fn visit_identifier_reference(&mut self, identifier: &IdentifierReference<'a>) {
            let name = identifier.name.as_str();
            self.0 |= matches!(
                name,
                "Object"
                    | "Reflect"
                    | "Proxy"
                    | "global"
                    | "globalThis"
                    | "Function"
                    | "eval"
                    | "$262"
            ) || exposes_prototype(name);
            self.0 |= name == "Date"
                && identifier.reference_id.get().is_some_and(|id| {
                    let reference = self.1.get_reference(id);
                    reference.symbol_id().is_none() && reference.is_write()
                });
        }

        fn visit_this_expression(&mut self, _: &ThisExpression) {
            self.0 = true;
        }
    }

    let mut observations = Observations(false, scope);
    observations.visit_program(program);
    observations.0
}

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_namespace_typeof(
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

    pub(super) fn check_intl_namespace_reference(
        &self,
        member: &MemberExpression<'_>,
    ) -> Result<()> {
        if let Some((object, key, _)) = intl::intl_literal_member(member)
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
                    "dyn.intl.collator_en_us",
                    1,
                    None,
                ),
                ("toLocaleString", Expression::BigIntLiteral(_)) => (
                    "BigInt.prototype.toLocaleString",
                    "dyn.intl.number_en_us",
                    0,
                    None,
                ),
                ("toLocaleString", _) if literal_number(receiver) => (
                    "Number.prototype.toLocaleString",
                    "dyn.intl.number_en_us",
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
                    (name, "dyn.intl.date_method_en_us", 0, Some(mode))
                }
                _ => return Ok(None),
            };
        if self.intl_prototype_observable()
            || member.optional
            || call.optional
            || iterators::has_spread(&call.arguments)
        {
            return Ok(None);
        }
        if let Some(mode) = date_mode
            && let [locale, Argument::ObjectExpression(options), ..] = call.arguments.as_slice()
            && super::intl::default_en_us(std::slice::from_ref(locale))
            && !iterators::has_spread(&call.arguments)
        {
            let defaults = match mode {
                0 => intl_date::DateDefaults::All,
                1 => intl_date::DateDefaults::Date,
                2 => intl_date::DateDefaults::Time,
                _ => unreachable!("only Date locale methods assign a defaults mode"),
            };
            return self
                .intl_date_method_with_options(call, &member.object, options, defaults)
                .map(Some);
        }
        if let Some(mode) = date_mode
            && call.arguments.len() >= 2
            && !iterators::has_spread(&call.arguments)
        {
            return self
                .intl_date_method_runtime(call, &member.object, mode)
                .map(Some);
        }
        if let Some(mode) = date_mode
            && call.arguments.len() <= 1
            && !super::intl::default_en_us(&call.arguments)
            && !iterators::has_spread(&call.arguments)
        {
            let receiver = self.expr(&member.object)?;
            let mut arguments = self.call_arguments(&call.arguments)?.into_iter();
            let locales = arguments.next().unwrap_or_else(|| self.undefined());
            return Ok(Some(self.checked_object_op(format!(
                "dyn.intl.date_method_at_locale {receiver}, {locales}, {mode}"
            ))));
        }
        if operation == "dyn.intl.number_en_us"
            && let [locale, Argument::ObjectExpression(options)] = call.arguments.as_slice()
            && !iterators::has_spread(&call.arguments)
            && let Some(skeleton) = intl_number::number_skeleton(options)
        {
            let receiver = self.expr(&member.object)?;
            let attributes = intl_number::skeleton_attribute(&skeleton);
            let op = if super::intl::default_en_us(std::slice::from_ref(locale)) {
                format!("{operation} {receiver}{attributes}")
            } else {
                let locales = self.call_arguments(&call.arguments[..1])?;
                let resolved = self.resolve_number_locale(&locales[0]);
                format!("dyn.intl.number_at_locale {resolved}, {receiver}{attributes}")
            };
            return Ok(Some(self.checked_object_op(op)));
        }
        if operation == "dyn.intl.number_en_us"
            && call.arguments.len() >= 2
            && !iterators::has_spread(&call.arguments)
        {
            let receiver = self.expr(&member.object)?;
            let (locale, skeleton, _) =
                self.configure_intl_number(&call.arguments, construct, false)?;
            return Ok(Some(
                self.configured_intl_number(&locale, &skeleton, &receiver, false),
            ));
        }
        if operation == "dyn.intl.number_en_us"
            && call.arguments.len() <= 1
            && !super::intl::default_en_us(&call.arguments)
            && !iterators::has_spread(&call.arguments)
        {
            let receiver = self.expr(&member.object)?;
            let mut locales = self.call_arguments(&call.arguments)?.into_iter();
            let locales = locales.next().unwrap_or_else(|| self.undefined());
            let resolved = self.resolve_number_locale(&locales);
            return Ok(Some(self.checked_object_op(format!(
                "dyn.intl.number_at_locale {resolved}, {receiver}"
            ))));
        }
        if operation == "dyn.intl.collator_en_us"
            && call.arguments.len() <= 2
            && !super::intl::default_en_us(call.arguments.get(1..).unwrap_or_default())
            && !iterators::has_spread(&call.arguments)
        {
            let receiver = self.expr(&member.object)?;
            let mut arguments = self.call_arguments(&call.arguments)?.into_iter();
            let right = arguments.next().unwrap_or_else(|| self.undefined());
            let locales = arguments.next().unwrap_or_else(|| self.undefined());
            let right = self.checked_object_op(format!("dyn.intl.to_string {right}"));
            let resolved = self.resolve_collator_locale(&locales);
            return Ok(Some(self.checked_object_op(format!(
                "dyn.intl.collator_at_locale {resolved}, {receiver}, {right}"
            ))));
        }
        if operation == "dyn.intl.collator_en_us"
            && let [_, locale, Argument::ObjectExpression(options)] = call.arguments.as_slice()
            && super::intl::default_en_us(std::slice::from_ref(locale))
            && !iterators::has_spread(&call.arguments)
            && let Some(attributes) = intl_collator::collator_attributes(options)
        {
            let receiver = self.expr(&member.object)?;
            let arguments = self.call_arguments(&call.arguments[..1])?;
            return Ok(Some(self.checked_object_op(format!(
                "{operation} {receiver}, {}{attributes}",
                arguments[0]
            ))));
        }
        if operation == "dyn.intl.collator_en_us"
            && call.arguments.len() > 2
            && !iterators::has_spread(&call.arguments)
        {
            let receiver = self.expr(&member.object)?;
            let arguments = self.call_arguments(&call.arguments)?;
            let right = self.checked_object_op(format!("dyn.intl.to_string {}", arguments[0]));
            let resolved = self.resolve_collator_options(&arguments[1], &arguments[2], true);
            return Ok(Some(self.checked_object_op(format!(
                "dyn.intl.collator_at_locale {resolved}, {receiver}, {right}"
            ))));
        }
        if !super::intl::default_en_us(call.arguments.get(locale_position..).unwrap_or_default())
            || iterators::has_spread(&call.arguments)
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
