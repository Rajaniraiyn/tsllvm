use std::collections::HashMap;

use oxc_ast::ast::*;
use oxc_ast_visit::{Visit, walk};
use oxc_semantic::Scoping;
use oxc_span::{GetSpan, Span};
use oxc_syntax::{scope::ScopeFlags, symbol::SymbolId};

use super::Hint;

pub(super) fn collect(program: &Program<'_>, scoping: &Scoping, table: &mut HashMap<Span, Hint>) {
    let mut annotations = Annotations::default();
    annotations.visit_program(program);
    let mut uses = Uses {
        annotations,
        scoping,
        table,
    };
    uses.visit_program(program);
}

#[derive(Default)]
struct Annotations {
    bindings: HashMap<SymbolId, Hint>,
    returns: HashMap<SymbolId, Hint>,
}

fn insert(
    table: &mut HashMap<SymbolId, Hint>,
    name: &BindingIdentifier<'_>,
    annotation: Option<&TSTypeAnnotation<'_>>,
) {
    if let Some((symbol, hint)) = name
        .symbol_id
        .get()
        .zip(annotation.and_then(|a| classify(&a.type_annotation)))
    {
        table.insert(symbol, hint);
    }
}

impl<'a> Visit<'a> for Annotations {
    fn visit_formal_parameter(&mut self, param: &FormalParameter<'a>) {
        if let Some(name) = param.pattern.get_binding_identifier() {
            insert(&mut self.bindings, name, param.type_annotation.as_deref());
        }
        walk::walk_formal_parameter(self, param);
    }

    fn visit_variable_declarator(&mut self, decl: &VariableDeclarator<'a>) {
        if let Some(name) = decl.id.get_binding_identifier() {
            insert(&mut self.bindings, name, decl.type_annotation.as_deref());
            let result = decl
                .init
                .as_ref()
                .and_then(|init| match init.without_parentheses() {
                    Expression::ArrowFunctionExpression(f) if !f.r#async => {
                        f.return_type.as_deref()
                    }
                    Expression::FunctionExpression(f) if !f.r#async && !f.generator => {
                        f.return_type.as_deref()
                    }
                    _ => None,
                });
            insert(&mut self.returns, name, result);
        }
        walk::walk_variable_declarator(self, decl);
    }

    fn visit_function(&mut self, function: &Function<'a>, flags: ScopeFlags) {
        if let Some(name) = &function.id
            && !function.r#async
            && !function.generator
            && function.body.is_some()
        {
            insert(&mut self.returns, name, function.return_type.as_deref());
        }
        walk::walk_function(self, function, flags);
    }
}

struct Uses<'s> {
    annotations: Annotations,
    scoping: &'s Scoping,
    table: &'s mut HashMap<Span, Hint>,
}

impl Uses<'_> {
    fn record(&mut self, span: Span, annotation: Option<&TSType<'_>>) {
        if let Some(hint) = annotation.and_then(classify) {
            self.table.insert(span, hint);
        }
    }

    fn symbol(&self, id: &IdentifierReference<'_>) -> Option<SymbolId> {
        self.scoping
            .get_reference(id.reference_id.get()?)
            .symbol_id()
    }
}

impl<'a> Visit<'a> for Uses<'_> {
    fn visit_function(&mut self, function: &Function<'a>, flags: ScopeFlags) {
        self.record(
            function.span,
            function.return_type.as_deref().map(|a| &a.type_annotation),
        );
        walk::walk_function(self, function, flags);
    }

    fn visit_arrow_function_expression(&mut self, function: &ArrowFunctionExpression<'a>) {
        self.record(
            function.span,
            function.return_type.as_deref().map(|a| &a.type_annotation),
        );
        walk::walk_arrow_function_expression(self, function);
    }

    fn visit_binding_identifier(&mut self, name: &BindingIdentifier<'a>) {
        if let Some(hint) = name
            .symbol_id
            .get()
            .and_then(|symbol| self.annotations.bindings.get(&symbol))
        {
            self.table.insert(name.span, *hint);
        }
    }

    fn visit_identifier_reference(&mut self, id: &IdentifierReference<'a>) {
        if let Some(hint) = self
            .symbol(id)
            .and_then(|symbol| self.annotations.bindings.get(&symbol))
        {
            self.table.insert(id.span, *hint);
        }
    }

    fn visit_call_expression(&mut self, call: &CallExpression<'a>) {
        if let Expression::Identifier(id) = call.callee.get_inner_expression()
            && let Some(hint) = self
                .symbol(id)
                .and_then(|symbol| self.annotations.returns.get(&symbol))
        {
            self.table.insert(call.span, *hint);
        }
        walk::walk_call_expression(self, call);
    }

    fn visit_expression(&mut self, expr: &Expression<'a>) {
        let annotation = match expr {
            Expression::TSAsExpression(node) => Some(&node.type_annotation),
            Expression::TSTypeAssertion(node) => Some(&node.type_annotation),
            _ => None,
        };
        self.record(expr.span(), annotation);
        walk::walk_expression(self, expr);
    }
}

pub(super) fn classify(ty: &TSType<'_>) -> Option<Hint> {
    Some(match ty {
        TSType::TSNumberKeyword(_) => Hint::Number,
        TSType::TSStringKeyword(_) | TSType::TSTemplateLiteralType(_) => Hint::String,
        TSType::TSBooleanKeyword(_) => Hint::Boolean,
        TSType::TSBigIntKeyword(_) => Hint::Bigint,
        TSType::TSFunctionType(_) | TSType::TSConstructorType(_) => Hint::Function,
        TSType::TSObjectKeyword(_)
        | TSType::TSTypeLiteral(_)
        | TSType::TSArrayType(_)
        | TSType::TSTupleType(_) => Hint::Object,
        TSType::TSParenthesizedType(ty) => return classify(&ty.type_annotation),
        TSType::TSLiteralType(ty) => match &ty.literal {
            TSLiteral::NumericLiteral(_) => Hint::Number,
            TSLiteral::BooleanLiteral(_) => Hint::Boolean,
            TSLiteral::BigIntLiteral(_) => Hint::Bigint,
            TSLiteral::StringLiteral(_) | TSLiteral::TemplateLiteral(_) => Hint::String,
            TSLiteral::UnaryExpression(expr) => match expr.argument {
                Expression::NumericLiteral(_) => Hint::Number,
                Expression::BigIntLiteral(_) => Hint::Bigint,
                _ => return None,
            },
        },
        TSType::TSUnionType(ty) => {
            let mut members = ty.types.iter();
            let first = classify(members.next()?)?;
            if members.all(|member| classify(member) == Some(first)) {
                first
            } else {
                return None;
            }
        }
        _ => return None,
    })
}
