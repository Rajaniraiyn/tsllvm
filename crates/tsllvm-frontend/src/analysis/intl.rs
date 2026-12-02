use oxc_ast_visit::{Visit, walk};
use oxc_semantic::Scoping;
use oxc_syntax::scope::ScopeFlags;

use super::*;

pub(crate) fn is_formatter(name: &str) -> bool {
    matches!(
        name,
        "Collator"
            | "DateTimeFormat"
            | "DisplayNames"
            | "ListFormat"
            | "Locale"
            | "NumberFormat"
            | "PluralRules"
            | "RelativeTimeFormat"
            | "Segmenter"
    )
}

pub(crate) fn is_intl_function(name: &str) -> bool {
    is_formatter(name) || matches!(name, "getCanonicalLocales" | "supportedValuesOf")
}

pub(crate) fn intl_literal_member<'a>(
    member: &'a MemberExpression<'_>,
) -> Option<(&'a Expression<'a>, &'a str, bool)> {
    match member {
        MemberExpression::StaticMemberExpression(member) => Some((
            &member.object,
            member.property.name.as_str(),
            member.optional,
        )),
        MemberExpression::ComputedMemberExpression(member) => {
            let Expression::StringLiteral(name) = unwrap(&member.expression) else {
                return None;
            };
            Some((&member.object, name.value.as_str()?, member.optional))
        }
        MemberExpression::PrivateFieldExpression(_) => None,
    }
}

pub(crate) fn intl_realm_owner<'a, 'ast>(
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
            if !is_intl_function(name) {
                return false;
            }
            let Some((base, key, _)) = unwrap(object)
                .as_member_expression()
                .and_then(intl_literal_member)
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
