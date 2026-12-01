//! Syntactic export discovery for the CommonJS ESM facade. Node's lexer
//! recognizes source patterns independently of symbol binding.

mod babel;

use std::collections::{HashMap, HashSet};

use oxc_ast::ast::*;
use oxc_ast_visit::{Visit, walk};
use oxc_span::{GetSpan, Span};
use oxc_syntax::identifier::is_identifier_start;
use oxc_syntax::operator::{AssignmentOperator, BinaryOperator};

#[derive(Default)]
pub(super) struct Exports {
    pub names: Vec<String>,
    pub reexports: Vec<Span>,
}

pub(super) fn scan(program: &Program<'_>) -> Exports {
    let mut scan = Scan {
        exports: Exports::default(),
        seen: HashSet::new(),
        brace_depth: 0,
        text: program.source_text,
        require_bindings: HashMap::new(),
    };
    scan.visit_program(program);
    scan.exports
}

fn identifier(expression: &Expression<'_>, expected: &str) -> bool {
    matches!(expression, Expression::Identifier(id) if id.name == expected)
}

fn exports_object(expression: &Expression<'_>) -> bool {
    identifier(expression, "exports")
        || matches!(expression, Expression::StaticMemberExpression(member) if module_exports(member))
}

fn module_exports(member: &StaticMemberExpression<'_>) -> bool {
    !member.optional && member.property.name == "exports" && identifier(&member.object, "module")
}

fn string_literal<'s>(expression: &'s Expression<'_>) -> Option<&'s str> {
    let Expression::StringLiteral(literal) = expression else {
        return None;
    };
    literal.value.as_str()
}

fn require_span(expression: &Expression<'_>) -> Option<Span> {
    let Expression::CallExpression(call) = expression else {
        return None;
    };
    if call.optional || !identifier(&call.callee, "require") {
        return None;
    }
    let [argument] = call.arguments.as_slice() else {
        return None;
    };
    string_literal(argument.as_expression()?)?;
    Some(call.span)
}

fn returned_expression<'s, 'a>(value: &'s Expression<'a>) -> Option<&'s Expression<'a>> {
    let Expression::FunctionExpression(function) = value else {
        return None;
    };
    if function.r#async
        || function.generator
        || !function.params.items.is_empty()
        || function.params.rest.is_some()
    {
        return None;
    }
    let body = function.body.as_ref()?;
    if !body.directives.is_empty() {
        return None;
    }
    let [Statement::ReturnStatement(statement)] = body.statements.as_slice() else {
        return None;
    };
    statement.argument.as_ref()
}

fn getter_exports(value: &Expression<'_>) -> bool {
    match returned_expression(value) {
        Some(Expression::Identifier(_)) => true,
        Some(Expression::StaticMemberExpression(member)) => {
            !member.optional && matches!(member.object, Expression::Identifier(_))
        }
        Some(Expression::ComputedMemberExpression(member)) => {
            !member.optional
                && matches!(member.object, Expression::Identifier(_))
                && string_literal(&member.expression).is_some()
        }
        _ => false,
    }
}

fn define_property_name<'s>(call: &'s CallExpression<'_>) -> Option<&'s str> {
    let Expression::StaticMemberExpression(member) = &call.callee else {
        return None;
    };
    if call.optional
        || member.optional
        || !identifier(&member.object, "Object")
        || member.property.name != "defineProperty"
    {
        return None;
    }
    let [target, name, descriptor] = call.arguments.as_slice() else {
        return None;
    };
    if !exports_object(target.as_expression()?) {
        return None;
    }
    let name = string_literal(name.as_expression()?)?;
    let Expression::ObjectExpression(descriptor) = descriptor.as_expression()? else {
        return None;
    };
    let mut properties = descriptor.properties.as_slice();
    if let [ObjectPropertyKind::ObjectProperty(first), rest @ ..] = properties
        && matches!(&first.key, PropertyKey::StaticIdentifier(key) if key.name == "enumerable")
        && matches!(first.value, Expression::BooleanLiteral(ref value) if value.value)
    {
        properties = rest;
    }
    let [ObjectPropertyKind::ObjectProperty(field), rest @ ..] = properties else {
        return None;
    };
    let PropertyKey::StaticIdentifier(key) = &field.key else {
        return None;
    };
    if field.kind != PropertyKind::Init {
        return None;
    }
    (key.name == "value" || (key.name == "get" && rest.is_empty() && getter_exports(&field.value)))
        .then_some(name)
}

struct Scan<'s> {
    exports: Exports,
    seen: HashSet<String>,
    brace_depth: usize,
    text: &'s str,
    require_bindings: HashMap<String, Span>,
}

impl Scan<'_> {
    fn named(&mut self, name: &str) {
        if !matches!(name, "default" | "module.exports") && self.seen.insert(name.into()) {
            self.exports.names.push(name.into());
        }
    }

    fn exported_member(&mut self, member: &MemberExpression<'_>) {
        if !member.optional() && exports_object(member.object()) {
            match member {
                MemberExpression::StaticMemberExpression(member) => {
                    if !member.property.span.source_text(self.text).contains('\\') {
                        self.named(member.property.name.as_str());
                    }
                }
                MemberExpression::ComputedMemberExpression(member) => {
                    if let Some(name) = string_literal(&member.expression) {
                        self.named(name);
                    }
                }
                MemberExpression::PrivateFieldExpression(_) => {}
            }
        }
    }

    fn object_assignment(&mut self, object: &ObjectExpression<'_>) {
        for property in &object.properties {
            let prop = match property {
                ObjectPropertyKind::SpreadProperty(spread) => {
                    self.exports
                        .reexports
                        .extend(require_span(&spread.argument));
                    continue;
                }
                ObjectPropertyKind::ObjectProperty(prop) => prop,
            };
            let key = match &prop.key {
                PropertyKey::StaticIdentifier(id) => {
                    let raw = id.span.source_text(self.text);
                    if let Some((prefix, _)) = raw.split_once('\\') {
                        // The lexer discovers the literal prefix before the escape.
                        if !prefix.is_empty() {
                            self.named(prefix);
                        }
                        break;
                    }
                    Some(id.name.as_str())
                }
                PropertyKey::StringLiteral(literal) if !prop.method => literal.value.as_str(),
                _ => None,
            };
            let Some(key) = key else { break };
            if prop.span.source_text(self.text).starts_with('[') {
                break;
            }
            if prop.kind == PropertyKind::Set {
                self.named("set");
                break;
            }
            if prop.kind != PropertyKind::Init {
                break;
            }
            if prop.method
                && let Expression::FunctionExpression(function) = &prop.value
            {
                if function.r#async {
                    self.named("async");
                    break;
                }
                if function.generator {
                    break;
                }
            }
            let simple = matches!(
                prop.value,
                Expression::Identifier(_)
                    | Expression::BooleanLiteral(_)
                    | Expression::NullLiteral(_)
                    | Expression::ThisExpression(_)
            );
            let value_text = prop.value.span().source_text(self.text);
            if !prop.shorthand && !prop.method && !value_text.starts_with(is_identifier_start) {
                break;
            }
            self.named(key);
            if !prop.shorthand && (!simple || value_text.contains('\\')) {
                break;
            }
        }
    }
}

impl<'a> Visit<'a> for Scan<'_> {
    fn visit_assignment_expression(&mut self, assignment: &AssignmentExpression<'a>) {
        if assignment.operator == AssignmentOperator::Assign {
            if matches!(&assignment.left, AssignmentTarget::StaticMemberExpression(member) if module_exports(member))
            {
                self.exports.reexports.clear();
                match &assignment.right {
                    Expression::ObjectExpression(object) => self.object_assignment(object),
                    expr => self.exports.reexports.extend(require_span(expr)),
                }
            } else if let Some(member) = assignment.left.as_member_expression() {
                self.exported_member(member);
            }
        }
        walk::walk_assignment_expression(self, assignment);
    }

    fn visit_binary_expression(&mut self, binary: &BinaryExpression<'a>) {
        // A leading '=' also matches the lexer's assignment pattern.
        if matches!(
            binary.operator,
            BinaryOperator::Equality | BinaryOperator::StrictEquality
        ) && let Some(member) = binary.left.as_member_expression()
        {
            if matches!(member, MemberExpression::StaticMemberExpression(member) if module_exports(member))
            {
                self.exports.reexports.clear();
            } else {
                self.exported_member(member);
            }
        }
        walk::walk_binary_expression(self, binary);
    }

    fn visit_call_expression(&mut self, call: &CallExpression<'a>) {
        if let Some(name) = define_property_name(call) {
            self.named(name);
        }
        let name = match &call.callee {
            Expression::Identifier(id) => Some(id.name.as_str()),
            Expression::StaticMemberExpression(member) => Some(member.property.name.as_str()),
            _ => None,
        };
        if self.brace_depth == 0 {
            if matches!(name, Some("__export" | "__exportStar"))
                && let Some(first) = call.arguments.first().and_then(Argument::as_expression)
            {
                self.exports.reexports.extend(require_span(first));
            }
            if let Some(name) = babel::binding(call)
                && let Some(&span) = self.require_bindings.get(name)
            {
                self.exports.reexports.push(span);
            }
        }
        walk::walk_call_expression(self, call);
    }

    fn visit_variable_declarator(&mut self, declaration: &VariableDeclarator<'a>) {
        if self.brace_depth == 0
            && let BindingPattern::BindingIdentifier(binding) = &declaration.id
            && let Some(initializer) = &declaration.init
        {
            let require = require_span(initializer).or_else(|| {
                let Expression::CallExpression(call) = initializer else {
                    return None;
                };
                if call.optional || !identifier(&call.callee, "_interopRequireWildcard") {
                    return None;
                }
                let [argument] = call.arguments.as_slice() else {
                    return None;
                };
                require_span(argument.as_expression()?)
            });
            if let Some(require) = require {
                self.require_bindings
                    .insert(binding.name.to_string(), require);
            }
        }
        walk::walk_variable_declarator(self, declaration);
    }

    fn visit_block_statement(&mut self, block: &BlockStatement<'a>) {
        self.brace_depth += 1;
        walk::walk_block_statement(self, block);
        self.brace_depth -= 1;
    }

    fn visit_function_body(&mut self, body: &FunctionBody<'a>) {
        self.brace_depth += 1;
        walk::walk_function_body(self, body);
        self.brace_depth -= 1;
    }

    fn visit_object_expression(&mut self, object: &ObjectExpression<'a>) {
        self.brace_depth += 1;
        walk::walk_object_expression(self, object);
        self.brace_depth -= 1;
    }
}
