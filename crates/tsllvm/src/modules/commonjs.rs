//! CommonJS wrapper recognition and static named-export detection.

use oxc_ast::ast::*;
use oxc_ast_visit::{Visit, walk};
use oxc_span::GetSpan;
use oxc_syntax::operator::{AssignmentOperator, BinaryOperator};

use super::*;
use std::collections::BTreeSet;

pub(crate) const WRAPPER_NAMES: &[&str] =
    &["require", "module", "exports", "__filename", "__dirname"];

pub(super) struct Require {
    pub specifier: String,
    pub target: ModuleId,
    pub method: bool,
}

pub(super) fn require_kind(callee: &Expression<'_>, scope: &Scoping) -> Option<bool> {
    match callee.without_parentheses() {
        Expression::Identifier(id) if id.name == "require" && unresolved(scope, id) => Some(false),
        Expression::StaticMemberExpression(member) if member.property.name == "require" => {
            is_wrapper_module(&member.object, scope).then_some(true)
        }
        Expression::ComputedMemberExpression(member) if matches!(member.expression.without_parentheses(), Expression::StringLiteral(name) if name.value == "require") => {
            is_wrapper_module(&member.object, scope).then_some(true)
        }
        _ => None,
    }
}

fn is_wrapper_module(expr: &Expression<'_>, scope: &Scoping) -> bool {
    matches!(expr.without_parentheses(), Expression::Identifier(id) if id.name == "module" && unresolved(scope, id))
}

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
    pub loader_observable: bool,
    pub names: BTreeSet<String>,
    pub reexport: Option<(u32, u32)>,
}

pub(super) fn inspect(program: &Program<'_>, scoping: &Scoping) -> Wrapper {
    let mut scan = Scan {
        scoping,
        wrapper: Wrapper::default(),
        nested: 0,
        this_depth: 0,
        text: program.source_text,
    };
    scan.visit_program(program);
    scan.wrapper
}

fn exports_object(object: &Expression<'_>) -> bool {
    matches!(object, Expression::Identifier(id) if id.name == "exports")
        || matches!(object, Expression::StaticMemberExpression(member) if module_exports(member))
}

fn module_exports(member: &StaticMemberExpression<'_>) -> bool {
    member.property.name == "exports"
        && matches!(&member.object, Expression::Identifier(id) if id.name == "module")
}

fn unresolved(scoping: &Scoping, id: &IdentifierReference<'_>) -> bool {
    id.reference_id
        .get()
        .is_none_or(|r| scoping.get_reference(r).symbol_id().is_none())
}

struct Scan<'s> {
    scoping: &'s Scoping,
    wrapper: Wrapper,
    nested: usize,
    this_depth: usize,
    text: &'s str,
}

impl<'a> Visit<'a> for Scan<'_> {
    fn visit_identifier_reference(&mut self, id: &IdentifierReference<'a>) {
        if unresolved(self.scoping, id) {
            self.wrapper.used |= WRAPPER_NAMES.contains(&id.name.as_str());
            self.wrapper.loader_observable |= matches!(id.name.as_str(), "module" | "require");
        }
    }

    fn visit_call_expression(&mut self, call: &CallExpression<'a>) {
        if require_kind(&call.callee, self.scoping) == Some(false) {
            self.wrapper.used = true;
            for argument in &call.arguments {
                self.visit_argument(argument);
            }
        } else {
            walk::walk_call_expression(self, call);
        }
    }

    fn visit_static_member_expression(&mut self, member: &StaticMemberExpression<'a>) {
        if member.property.name == "exports" && is_wrapper_module(&member.object, self.scoping) {
            self.wrapper.used = true;
        } else {
            walk::walk_static_member_expression(self, member);
        }
    }

    fn visit_computed_member_expression(&mut self, member: &ComputedMemberExpression<'a>) {
        if matches!(member.expression.without_parentheses(), Expression::StringLiteral(key) if key.value == "exports")
            && is_wrapper_module(&member.object, self.scoping)
        {
            self.wrapper.used = true;
        } else {
            walk::walk_computed_member_expression(self, member);
        }
    }

    fn visit_assignment_expression(&mut self, assign: &AssignmentExpression<'a>) {
        if assign.operator == AssignmentOperator::Assign {
            match &assign.left {
                AssignmentTarget::StaticMemberExpression(member) if module_exports(member) => {
                    self.wrapper.reexport = None;
                    match &assign.right {
                        Expression::CallExpression(call) if matches!(&call.callee, Expression::Identifier(id) if id.name == "require") =>
                        {
                            self.wrapper.reexport = Some((call.span.start, call.span.end));
                        }
                        Expression::ObjectExpression(object) => {
                            for property in &object.properties {
                                let ObjectPropertyKind::ObjectProperty(prop) = property else {
                                    continue;
                                };
                                let key = match &prop.key {
                                    PropertyKey::StaticIdentifier(id) => Some(id.name.as_str()),
                                    PropertyKey::StringLiteral(literal) => literal.value.as_str(),
                                    _ => None,
                                };
                                let Some(key) = key else { break };
                                if prop.kind != PropertyKind::Init {
                                    break;
                                }
                                let simple = matches!(
                                    &prop.value,
                                    Expression::Identifier(_)
                                        | Expression::BooleanLiteral(_)
                                        | Expression::NullLiteral(_)
                                        | Expression::ThisExpression(_)
                                );
                                let method = prop.method
                                    && matches!(&prop.key, PropertyKey::StaticIdentifier(_));
                                let starts_identifier = !prop.method
                                    && self.text[prop.value.span().start as usize..]
                                        .chars()
                                        .next()
                                        .is_some_and(|ch| {
                                            ch.is_alphabetic() || matches!(ch, '_' | '$' | '\\')
                                        });
                                if !prop.shorthand && !method && !starts_identifier {
                                    break;
                                }
                                self.wrapper.names.insert(key.into());
                                if !prop.shorthand && !simple {
                                    break;
                                }
                            }
                        }
                        _ => {}
                    }
                }
                AssignmentTarget::StaticMemberExpression(member)
                    if exports_object(&member.object) =>
                {
                    self.wrapper.names.insert(member.property.name.to_string());
                }
                AssignmentTarget::ComputedMemberExpression(member)
                    if exports_object(&member.object) =>
                {
                    if let Expression::StringLiteral(key) = &member.expression
                        && let Some(name) = key.value.as_str()
                    {
                        self.wrapper.names.insert(name.into());
                    }
                }
                AssignmentTarget::AssignmentTargetIdentifier(id)
                    if WRAPPER_NAMES.contains(&id.name.as_str())
                        && unresolved(self.scoping, id) =>
                {
                    self.visit_identifier_reference(id);
                }
                _ => {}
            }
        }
        walk::walk_assignment_expression(self, assign);
    }

    fn visit_binary_expression(&mut self, binary: &BinaryExpression<'a>) {
        // The upstream lexer sees the leading '=' in equality operators.
        if matches!(
            binary.operator,
            BinaryOperator::Equality | BinaryOperator::StrictEquality
        ) {
            match &binary.left {
                Expression::StaticMemberExpression(member) if module_exports(member) => {
                    self.wrapper.reexport = None;
                }
                Expression::StaticMemberExpression(member) if exports_object(&member.object) => {
                    self.wrapper.names.insert(member.property.name.to_string());
                }
                Expression::ComputedMemberExpression(member) if exports_object(&member.object) => {
                    if let Expression::StringLiteral(key) = &member.expression
                        && let Some(name) = key.value.as_str()
                    {
                        self.wrapper.names.insert(name.into());
                    }
                }
                _ => {}
            }
        }
        walk::walk_binary_expression(self, binary);
    }

    fn visit_return_statement(&mut self, ret: &ReturnStatement<'a>) {
        self.wrapper.used |= self.nested == 0;
        walk::walk_return_statement(self, ret);
    }

    fn visit_function(&mut self, function: &Function<'a>, flags: oxc_syntax::scope::ScopeFlags) {
        self.nested += 1;
        self.this_depth += 1;
        walk::walk_function(self, function, flags);
        self.nested -= 1;
        self.this_depth -= 1;
    }

    fn visit_arrow_function_expression(&mut self, function: &ArrowFunctionExpression<'a>) {
        self.nested += 1;
        walk::walk_arrow_function_expression(self, function);
        self.nested -= 1;
    }

    fn visit_this_expression(&mut self, _: &ThisExpression) {
        self.wrapper.used |= self.this_depth == 0;
    }
}
