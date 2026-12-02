use oxc_ast_visit::{Visit, walk};
use oxc_semantic::Scoping;

use super::*;

pub(crate) fn references_eval(program: &Program<'_>, scoping: &Scoping) -> bool {
    struct References(bool);

    impl<'a> Visit<'a> for References {
        fn visit_static_member_expression(&mut self, member: &StaticMemberExpression<'a>) {
            self.0 |= member.property.name == "eval";
            if !self.0 {
                walk::walk_static_member_expression(self, member);
            }
        }

        fn visit_computed_member_expression(&mut self, member: &ComputedMemberExpression<'a>) {
            self.0 |= matches!(unwrap(&member.expression),
                Expression::StringLiteral(key) if key.value == "eval");
            if !self.0 {
                walk::walk_computed_member_expression(self, member);
            }
        }

        fn visit_binding_property(&mut self, property: &BindingProperty<'a>) {
            self.0 |= property_name(&property.key) == Some("eval");
            if !self.0 {
                walk::walk_binding_property(self, property);
            }
        }
    }

    let mut references = References(scoping.root_unresolved_references().contains_key("eval"));
    if !references.0 {
        references.visit_program(program);
    }
    references.0
}
