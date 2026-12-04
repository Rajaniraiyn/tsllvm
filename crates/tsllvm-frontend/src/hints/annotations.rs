use std::collections::HashMap;

use oxc_ast::ast::*;
use oxc_ast_visit::{Visit, walk};
use oxc_semantic::Scoping;
use oxc_span::{GetSpan, Span};
use oxc_syntax::{scope::ScopeFlags, symbol::SymbolId};

use super::{Hint, enums::EnumHints};

pub(super) fn collect(program: &Program<'_>, scoping: &Scoping, table: &mut HashMap<Span, Hint>) {
    collect_with(program, scoping, EnumHints::collect(program), table);
}

/// Sites whose annotation predicts a hint only through an enum type.
pub(super) fn enum_sites(program: &Program<'_>, scoping: &Scoping) -> HashMap<Span, Hint> {
    let mut sites = HashMap::new();
    collect(program, scoping, &mut sites);
    let mut plain = HashMap::new();
    collect_with(program, scoping, EnumHints::default(), &mut plain);
    sites.retain(|span, hint| plain.get(span) != Some(hint));
    sites
}

fn collect_with(
    program: &Program<'_>,
    scoping: &Scoping,
    enums: EnumHints,
    table: &mut HashMap<Span, Hint>,
) {
    let mut annotations = Annotations {
        enums,
        scoping,
        bindings: HashMap::new(),
        returns: HashMap::new(),
    };
    annotations.visit_program(program);
    let mut uses = Uses { annotations, table };
    uses.visit_program(program);
}

struct Annotations<'s> {
    enums: EnumHints,
    scoping: &'s Scoping,
    bindings: HashMap<SymbolId, Hint>,
    returns: HashMap<SymbolId, Hint>,
}

fn insert(table: &mut HashMap<SymbolId, Hint>, name: &BindingIdentifier<'_>, hint: Option<Hint>) {
    if let Some((symbol, hint)) = name.symbol_id.get().zip(hint) {
        table.insert(symbol, hint);
    }
}

impl Annotations<'_> {
    fn classify(&self, ty: &TSType<'_>) -> Option<Hint> {
        classify_with(ty, &|reference| self.enums.get(reference, self.scoping))
    }

    fn annotation(&self, annotation: Option<&TSTypeAnnotation<'_>>) -> Option<Hint> {
        self.classify(&annotation?.type_annotation)
    }
}

impl<'a> Visit<'a> for Annotations<'_> {
    fn visit_formal_parameter(&mut self, param: &FormalParameter<'a>) {
        if let Some(name) = param.pattern.get_binding_identifier() {
            let hint = self.annotation(param.type_annotation.as_deref());
            insert(&mut self.bindings, name, hint);
        }
        walk::walk_formal_parameter(self, param);
    }

    fn visit_variable_declarator(&mut self, decl: &VariableDeclarator<'a>) {
        if let Some(name) = decl.id.get_binding_identifier() {
            let hint = self.annotation(decl.type_annotation.as_deref());
            insert(&mut self.bindings, name, hint);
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
            let hint = self.annotation(result);
            insert(&mut self.returns, name, hint);
        }
        walk::walk_variable_declarator(self, decl);
    }

    fn visit_function(&mut self, function: &Function<'a>, flags: ScopeFlags) {
        if let Some(name) = &function.id
            && !function.r#async
            && !function.generator
            && function.body.is_some()
        {
            let hint = self.annotation(function.return_type.as_deref());
            insert(&mut self.returns, name, hint);
        }
        walk::walk_function(self, function, flags);
    }
}

struct Uses<'s> {
    annotations: Annotations<'s>,
    table: &'s mut HashMap<Span, Hint>,
}

impl Uses<'_> {
    fn record(&mut self, span: Span, annotation: Option<&TSType<'_>>) {
        if let Some(hint) = annotation.and_then(|ty| self.annotations.classify(ty)) {
            self.table.insert(span, hint);
        }
    }

    fn symbol(&self, id: &IdentifierReference<'_>) -> Option<SymbolId> {
        self.annotations
            .scoping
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
    classify_with(ty, &|_| None)
}

fn classify_with(
    ty: &TSType<'_>,
    reference: &impl Fn(&TSTypeReference<'_>) -> Option<Hint>,
) -> Option<Hint> {
    let classify = |ty| classify_with(ty, reference);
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
        TSType::TSTypeReference(ty) => return reference(ty),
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
