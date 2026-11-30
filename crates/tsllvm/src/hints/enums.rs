use std::collections::HashMap;

use oxc_ast::ast::*;
use oxc_ast_visit::Visit;
use oxc_semantic::Scoping;
use oxc_syntax::symbol::SymbolId;

use super::Hint;

#[derive(Default)]
pub(super) struct EnumHints(HashMap<SymbolId, Hint>);

impl EnumHints {
    pub(super) fn collect(program: &Program<'_>) -> Self {
        let mut enums = Self::default();
        enums.visit_program(program);
        enums
    }

    pub(super) fn get(&self, ty: &TSTypeReference<'_>, scoping: &Scoping) -> Option<Hint> {
        let name = match &ty.type_name {
            TSTypeName::QualifiedName(member) => &member.left,
            name => name,
        };
        let TSTypeName::IdentifierReference(name) = name else {
            return None;
        };
        let id = scoping
            .get_reference(name.reference_id.get()?)
            .symbol_id()?;
        self.0.get(&id).copied()
    }
}

impl<'a> Visit<'a> for EnumHints {
    fn visit_ts_enum_declaration(&mut self, declaration: &TSEnumDeclaration<'a>) {
        let Some(symbol) = declaration.id.symbol_id.get() else {
            return;
        };
        let mut hints = declaration.body.members.iter().map(|member| {
            match member
                .initializer
                .as_ref()
                .map(Expression::without_parentheses)
            {
                None | Some(Expression::NumericLiteral(_)) => Some(Hint::Number),
                Some(Expression::UnaryExpression(unary))
                    if matches!(unary.argument, Expression::NumericLiteral(_)) =>
                {
                    Some(Hint::Number)
                }
                Some(Expression::StringLiteral(_)) => Some(Hint::String),
                _ => None,
            }
        });
        if let Some(Some(first)) = hints.next()
            && hints.all(|hint| hint == Some(first))
        {
            self.0.insert(symbol, first);
        }
    }
}
