//! CommonJS wrapper recognition while ordinary object lowering is unavailable.

use oxc_ast::ast::*;
use oxc_ast_visit::{Visit, walk};
use oxc_syntax::operator::AssignmentOperator;

use super::*;

pub(crate) const WRAPPER_NAMES: &[&str] =
    &["require", "module", "exports", "__filename", "__dirname"];

pub(super) fn wrapper_declaration(scoping: &Scoping) -> Option<SymbolId> {
    scoping.symbol_ids().find(|&sym| {
        scoping.symbol_scope_id(sym) == scoping.root_scope_id()
            && scoping.symbol_flags(sym).is_value()
            && WRAPPER_NAMES.contains(&scoping.symbol_name(sym))
    })
}

#[derive(Default)]
pub(super) struct Wrapper {
    pub used: bool,
    pub replaces_exports: bool,
}

pub(super) fn inspect(program: &Program<'_>, scoping: &Scoping) -> Wrapper {
    let mut scan = Scan {
        scoping,
        used: false,
        returns: false,
        nested: 0,
    };
    scan.visit_program(program);
    // A direct replacement dominates any successful completion of the
    // wrapper, provided no branch can return before reaching it.
    let replaces_exports = program.body.iter().any(|stmt| {
        let Statement::ExpressionStatement(stmt) = stmt else {
            return false;
        };
        let Expression::AssignmentExpression(assign) = stmt.expression.without_parentheses() else {
            return false;
        };
        assign.operator == AssignmentOperator::Assign
            && assign.left.as_member_expression().is_some_and(|member| {
                let MemberExpression::StaticMemberExpression(member) = member else {
                    return false;
                };
                is_exports(member, scoping)
            })
    }) && !scan.returns;
    Wrapper {
        used: scan.used,
        replaces_exports,
    }
}

pub(crate) fn is_exports(member: &StaticMemberExpression<'_>, scoping: &Scoping) -> bool {
    if let Expression::Identifier(id) = member.object.without_parentheses() {
        member.property.name == "exports" && id.name == "module" && unresolved(scoping, id)
    } else {
        false
    }
}

fn unresolved(scoping: &Scoping, id: &IdentifierReference<'_>) -> bool {
    id.reference_id
        .get()
        .is_none_or(|r| scoping.get_reference(r).symbol_id().is_none())
}

struct Scan<'s> {
    scoping: &'s Scoping,
    used: bool,
    returns: bool,
    nested: usize,
}

impl<'a> Visit<'a> for Scan<'_> {
    fn visit_identifier_reference(&mut self, id: &IdentifierReference<'a>) {
        self.used |= WRAPPER_NAMES.contains(&id.name.as_str()) && unresolved(self.scoping, id);
    }

    fn visit_return_statement(&mut self, ret: &ReturnStatement<'a>) {
        if self.nested == 0 {
            self.used = true;
            self.returns = true;
        }
        walk::walk_return_statement(self, ret);
    }

    fn visit_function(&mut self, function: &Function<'a>, flags: oxc_syntax::scope::ScopeFlags) {
        self.nested += 1;
        walk::walk_function(self, function, flags);
        self.nested -= 1;
    }

    fn visit_arrow_function_expression(&mut self, function: &ArrowFunctionExpression<'a>) {
        self.nested += 1;
        walk::walk_arrow_function_expression(self, function);
        self.nested -= 1;
    }

    fn visit_this_expression(&mut self, _: &ThisExpression) {
        self.used = true;
    }
}
