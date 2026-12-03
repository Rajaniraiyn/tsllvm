//! Whole-program syntax facts computed before lowering. The module graph
//! records them per module and the emitter reads them; neither owns them.

use oxc_ast::ast::*;
use oxc_ast_visit::{Visit, walk};
use oxc_syntax::operator::LogicalOperator;

mod eval;
mod intl;
mod realm;
mod top_level_await;

pub(crate) use eval::references_eval;
pub(crate) use intl::{
    intl_literal_member, intl_realm_owner, is_formatter, is_intl_function, observes_intl_global,
    observes_primitive_prototypes,
};
pub(crate) use realm::{
    constructor_callee, is_host_global, member_path, node_global_type, observes_realm,
    realm_binding,
};
pub(crate) use top_level_await::has_top_level_await;

pub(crate) fn has_dynamic_import(program: &Program<'_>) -> bool {
    struct Imports(bool);

    impl<'a> Visit<'a> for Imports {
        fn visit_expression(&mut self, expression: &Expression<'a>) {
            if !self.0 {
                walk::walk_expression(self, expression);
            }
        }

        fn visit_import_expression(&mut self, _: &ImportExpression<'a>) {
            self.0 = true;
        }
    }

    let mut imports = Imports(false);
    imports.visit_program(program);
    imports.0
}

/// Strip grouping parentheses and erased TypeScript wrappers. Grouping does
/// not apply GetValue, so `typeof (x)` and `(f)()` behave like `typeof x`
/// and `f()` (ECMA-262 13.2.9).
pub(crate) fn unwrap<'b, 'a>(mut e: &'b Expression<'a>) -> &'b Expression<'a> {
    loop {
        e = match e {
            Expression::ParenthesizedExpression(p) => &p.expression,
            Expression::TSAsExpression(t) => &t.expression,
            Expression::TSSatisfiesExpression(t) => &t.expression,
            Expression::TSNonNullExpression(t) => &t.expression,
            Expression::TSTypeAssertion(t) => &t.expression,
            Expression::TSInstantiationExpression(t) => &t.expression,
            _ => return e,
        };
    }
}

pub(crate) fn property_name<'a>(key: &'a PropertyKey<'a>) -> Option<&'a str> {
    match key {
        PropertyKey::StaticIdentifier(id) => Some(id.name.as_str()),
        PropertyKey::StaticStringLiteral(string) | PropertyKey::StringLiteral(string) => {
            string.value.as_str()
        }
        _ => None,
    }
}

pub(crate) fn boolean_literal(expr: &Expression<'_>) -> Option<bool> {
    match unwrap(expr) {
        Expression::BooleanLiteral(literal) => Some(literal.value),
        _ => None,
    }
}

pub(crate) fn literal_short_circuit<'e, 'a>(
    expression: &'e LogicalExpression<'a>,
) -> Option<&'e Expression<'a>> {
    let condition = boolean_literal(&expression.left)?;
    let evaluate_right = match expression.operator {
        LogicalOperator::And => condition,
        LogicalOperator::Or => !condition,
        LogicalOperator::Coalesce => false,
    };
    Some(if evaluate_right {
        &expression.right
    } else {
        &expression.left
    })
}

pub(crate) fn has_spread(arguments: &[Argument<'_>]) -> bool {
    arguments
        .iter()
        .any(|arg| matches!(arg, Argument::SpreadElement(_)))
}
