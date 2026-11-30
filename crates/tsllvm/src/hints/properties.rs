use std::collections::HashMap;

use oxc_ast::ast::*;
use oxc_ast_visit::{Visit, walk};
use oxc_semantic::Scoping;
use oxc_syntax::symbol::SymbolId;

use super::{ElementHint, Hint, Projections, PropertyHint, annotations::classify};

pub(super) fn collect(program: &Program<'_>, scoping: &Scoping) -> Projections {
    let mut records = Records {
        scoping,
        shapes: HashMap::new(),
        bindings: HashMap::new(),
    };
    records.visit_program(program);
    let mut reads = Reads {
        records,
        hints: Projections::default(),
    };
    reads.visit_program(program);
    reads.hints
}

struct Field<'a> {
    name: &'a str,
    hint: Option<Hint>,
    readonly: bool,
}

enum Layout<'a> {
    Named(SymbolId),
    Inline(Vec<Field<'a>>),
    Elements(ElementHint),
}

struct Records<'a, 's> {
    scoping: &'s Scoping,
    shapes: HashMap<SymbolId, Vec<Field<'a>>>,
    bindings: HashMap<SymbolId, Layout<'a>>,
}

fn field<'a>(
    key: &PropertyKey<'a>,
    annotation: Option<&TSTypeAnnotation<'_>>,
    readonly: bool,
) -> Option<Field<'a>> {
    let PropertyKey::StaticIdentifier(key) = key else {
        return None;
    };
    Some(Field {
        name: key.name.as_str(),
        hint: annotation.and_then(|a| classify(&a.type_annotation)),
        readonly,
    })
}

fn signature_fields<'a>(members: &[TSSignature<'a>]) -> Option<Vec<Field<'a>>> {
    members
        .iter()
        .map(|member| {
            let TSSignature::TSPropertySignature(prop) = member else {
                return None;
            };
            field(&prop.key, prop.type_annotation.as_deref(), prop.readonly)
        })
        .collect()
}

impl<'a> Records<'a, '_> {
    fn symbol(&self, id: &IdentifierReference<'_>) -> Option<SymbolId> {
        self.scoping
            .get_reference(id.reference_id.get()?)
            .symbol_id()
    }

    fn layout(&self, ty: &TSType<'a>) -> Option<Layout<'a>> {
        if let Some(hint) = ElementHint::for_type(ty) {
            return Some(Layout::Elements(hint));
        }
        match ty {
            TSType::TSTypeReference(reference) => {
                let TSTypeName::IdentifierReference(name) = &reference.type_name else {
                    return None;
                };
                Some(Layout::Named(self.symbol(name)?))
            }
            TSType::TSTypeLiteral(literal) => {
                Some(Layout::Inline(signature_fields(&literal.members)?))
            }
            TSType::TSParenthesizedType(ty) => self.layout(&ty.type_annotation),
            _ => None,
        }
    }

    fn bind(
        &mut self,
        pattern: &BindingPattern<'a>,
        annotation: Option<&TSTypeAnnotation<'a>>,
        init: Option<&Expression<'a>>,
    ) {
        let Some(symbol) = pattern
            .get_binding_identifier()
            .and_then(|id| id.symbol_id.get())
        else {
            return;
        };
        let layout = annotation
            .and_then(|a| self.layout(&a.type_annotation))
            .or_else(|| {
                let Expression::TSAsExpression(assertion) = init?.without_parentheses() else {
                    return None;
                };
                if !assertion.type_annotation.is_const_type_reference() {
                    return self.layout(&assertion.type_annotation);
                }
                let expr = assertion.expression.without_parentheses();
                if let Expression::ArrayExpression(array) = expr
                    && array
                        .elements
                        .iter()
                        .all(|e| matches!(e, ArrayExpressionElement::NumericLiteral(_)))
                {
                    return Some(Layout::Elements(ElementHint::NUMBERS));
                }
                let Expression::ObjectExpression(literal) = expr else {
                    return None;
                };
                let fields = literal
                    .properties
                    .iter()
                    .map(|entry| {
                        let ObjectPropertyKind::ObjectProperty(prop) = entry else {
                            return None;
                        };
                        let mut f = field(&prop.key, None, true)?;
                        if prop.kind != PropertyKind::Init || f.name == "__proto__" {
                            return None;
                        }
                        f.hint = match prop.value.without_parentheses() {
                            Expression::NumericLiteral(_) => Some(Hint::Number),
                            Expression::BooleanLiteral(_) => Some(Hint::Boolean),
                            Expression::StringLiteral(_) => Some(Hint::String),
                            Expression::BigIntLiteral(_) => Some(Hint::Bigint),
                            _ => None,
                        };
                        Some(f)
                    })
                    .collect::<Option<Vec<_>>>()?;
                Some(Layout::Inline(fields))
            });
        if let Some(layout) = layout {
            self.bindings.insert(symbol, layout);
        }
    }
}

impl<'a> Visit<'a> for Records<'a, '_> {
    fn visit_ts_interface_declaration(&mut self, interface: &TSInterfaceDeclaration<'a>) {
        if interface.extends.is_empty()
            && let Some(symbol) = interface.id.symbol_id.get()
            && let Some(fields) = signature_fields(&interface.body.body)
        {
            self.shapes.insert(symbol, fields);
        }
        walk::walk_ts_interface_declaration(self, interface);
    }

    fn visit_class(&mut self, class: &Class<'a>) {
        if class.heritage.is_none()
            && let Some(symbol) = class.id.as_ref().and_then(|id| id.symbol_id.get())
        {
            let fields = class
                .body
                .body
                .iter()
                .filter_map(|entry| match entry {
                    ClassElement::PropertyDefinition(prop) if !prop.r#static && !prop.declare => {
                        Some(prop)
                    }
                    _ => None,
                })
                .map(|prop| field(&prop.key, prop.type_annotation.as_deref(), prop.readonly))
                .collect::<Option<Vec<_>>>();
            if let Some(fields) = fields {
                self.shapes.insert(symbol, fields);
            }
        }
        walk::walk_class(self, class);
    }

    fn visit_formal_parameter(&mut self, param: &FormalParameter<'a>) {
        self.bind(&param.pattern, param.type_annotation.as_deref(), None);
        walk::walk_formal_parameter(self, param);
    }

    fn visit_variable_declarator(&mut self, decl: &VariableDeclarator<'a>) {
        self.bind(
            &decl.id,
            decl.type_annotation.as_deref(),
            decl.init.as_ref(),
        );
        walk::walk_variable_declarator(self, decl);
    }
}

struct Reads<'a, 's> {
    records: Records<'a, 's>,
    hints: Projections,
}

impl Reads<'_, '_> {
    fn layout(&self, receiver: &Expression<'_>) -> Option<&Layout<'_>> {
        let Expression::Identifier(receiver) = receiver.get_inner_expression() else {
            return None;
        };
        let symbol = self.records.symbol(receiver)?;
        self.records.bindings.get(&symbol)
    }

    fn hint(&self, member: &StaticMemberExpression<'_>) -> Option<PropertyHint> {
        let fields = match self.layout(&member.object)? {
            Layout::Named(name) => self.records.shapes.get(name)?,
            Layout::Inline(fields) => fields,
            Layout::Elements(_) => return None,
        };
        let (slot, field) = fields
            .iter()
            .enumerate()
            .find(|(_, f)| f.name == member.property.name.as_str())?;
        Some(PropertyHint {
            slot: u32::try_from(slot).ok()?,
            value: field.hint,
            readonly: field.readonly,
        })
    }
}

impl<'a> Visit<'a> for Reads<'a, '_> {
    fn visit_static_member_expression(&mut self, member: &StaticMemberExpression<'a>) {
        if let Some(hint) = self.hint(member) {
            self.hints.properties.insert(member.span, hint);
        }
        walk::walk_static_member_expression(self, member);
    }

    fn visit_computed_member_expression(&mut self, member: &ComputedMemberExpression<'a>) {
        if let Some(&Layout::Elements(hint)) = self.layout(&member.object) {
            self.hints.elements.insert(member.span, hint);
        }
        walk::walk_computed_member_expression(self, member);
    }
}
