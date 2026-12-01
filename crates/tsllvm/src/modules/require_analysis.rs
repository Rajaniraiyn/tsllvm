//! Discover a finite set of requests through wrapper references and const aliases.

use std::path::PathBuf;

use super::*;
use oxc_ast::ast::*;
use oxc_ast_visit::{Visit, walk};
use oxc_syntax::operator::BinaryOperator;

const MAX_REQUESTS: usize = 4096;
const MAX_DEPTH: usize = 32;

#[derive(Clone, Copy, PartialEq, Eq)]
enum Value {
    Require,
    Resolve,
    Module,
    Method,
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) enum Operation {
    Load,
    Resolve,
}

pub(super) struct Aliases<'a> {
    initializers: HashMap<SymbolId, &'a Expression<'a>>,
    filename: PathBuf,
}

impl<'a> Aliases<'a> {
    pub(super) fn collect(program: &Program<'a>, filename: &Path) -> Self {
        let mut aliases = Self {
            initializers: HashMap::new(),
            filename: filename.to_owned(),
        };
        aliases.visit_program(program);
        aliases
    }

    fn initializer(
        &self,
        scope: &Scoping,
        id: &IdentifierReference<'_>,
    ) -> Option<&'a Expression<'a>> {
        let symbol = scope.get_reference(id.reference_id.get()?).symbol_id()?;
        self.initializers.get(&symbol).copied()
    }

    fn value(&self, expression: &Expression<'_>, scope: &Scoping, depth: usize) -> Option<Value> {
        if depth == MAX_DEPTH {
            return None;
        }
        match expression.without_parentheses() {
            Expression::Identifier(id) => {
                if commonjs::wrapper_reference(scope, id) {
                    return match id.name.as_str() {
                        "require" => Some(Value::Require),
                        "module" => Some(Value::Module),
                        _ => None,
                    };
                }
                self.value(self.initializer(scope, id)?, scope, depth + 1)
            }
            Expression::StaticMemberExpression(member) if member.property.name == "require" => {
                (self.value(&member.object, scope, depth + 1) == Some(Value::Module))
                    .then_some(Value::Method)
            }
            Expression::StaticMemberExpression(member) if member.property.name == "resolve" => {
                (self.value(&member.object, scope, depth + 1) == Some(Value::Require))
                    .then_some(Value::Resolve)
            }
            Expression::ComputedMemberExpression(member) if matches!(member.expression.without_parentheses(), Expression::StringLiteral(name) if name.value == "resolve") => {
                (self.value(&member.object, scope, depth + 1) == Some(Value::Require))
                    .then_some(Value::Resolve)
            }
            Expression::ComputedMemberExpression(member) if matches!(member.expression.without_parentheses(), Expression::StringLiteral(name) if name.value == "require") => {
                (self.value(&member.object, scope, depth + 1) == Some(Value::Module))
                    .then_some(Value::Method)
            }
            _ => None,
        }
    }

    pub(super) fn arguments<'b>(
        &self,
        call: &'b CallExpression<'a>,
        scope: &Scoping,
    ) -> Option<(Operation, &'b [Argument<'a>])> {
        let callee = call.callee.without_parentheses();
        if self.value(callee, scope, 0) == Some(Value::Resolve) {
            return Some((Operation::Resolve, call.arguments.as_slice()));
        }
        if let Some(value @ (Value::Require | Value::Method)) = self.value(callee, scope, 0) {
            // A detached Module.prototype.require has no importer. Its .call
            // form below can provide the original module as the receiver.
            return (value == Value::Require || callee.as_member_expression().is_some())
                .then_some((Operation::Load, call.arguments.as_slice()));
        }
        if let Expression::StaticMemberExpression(member) = callee
            && member.property.name == "call"
        {
            let (receiver, arguments) = call.arguments.split_first()?;
            match self.value(&member.object, scope, 0)? {
                Value::Require => return Some((Operation::Load, arguments)),
                Value::Resolve => return Some((Operation::Resolve, arguments)),
                Value::Method
                    if self.value(receiver.as_expression()?, scope, 0) == Some(Value::Module) =>
                {
                    return Some((Operation::Load, arguments));
                }
                _ => {}
            }
        }
        None
    }

    pub(super) fn candidates(
        &self,
        expression: &Expression<'_>,
        scope: &Scoping,
        depth: usize,
    ) -> Option<Vec<String>> {
        if depth == MAX_DEPTH {
            return None;
        }
        if let Some(text) = dynamic::constant_specifier(expression) {
            return Some(vec![text]);
        }
        let mut result = match expression.without_parentheses() {
            Expression::Identifier(id)
                if id.name == "__filename" && commonjs::unresolved(scope, id) =>
            {
                vec![self.filename.to_str()?.into()]
            }
            Expression::Identifier(id)
                if id.name == "__dirname" && commonjs::unresolved(scope, id) =>
            {
                vec![self.filename.parent()?.to_str()?.into()]
            }
            Expression::Identifier(id) => {
                self.candidates(self.initializer(scope, id)?, scope, depth + 1)?
            }
            Expression::ConditionalExpression(choice) => {
                let mut values = self.candidates(&choice.consequent, scope, depth + 1)?;
                values.extend(self.candidates(&choice.alternate, scope, depth + 1)?);
                values
            }
            Expression::BinaryExpression(binary) if binary.operator == BinaryOperator::Addition => {
                let left = self.candidates(&binary.left, scope, depth + 1)?;
                let right = self.candidates(&binary.right, scope, depth + 1)?;
                join(left, &right)?
            }
            Expression::TemplateLiteral(template) => {
                let mut values = vec![String::new()];
                for (i, quasi) in template.quasis.iter().enumerate() {
                    let text = quasi.value.cooked?.as_str()?;
                    for value in &mut values {
                        value.push_str(text);
                    }
                    if let Some(expression) = template.expressions.get(i) {
                        let suffixes = self.candidates(expression, scope, depth + 1)?;
                        values = join(values, &suffixes)?;
                    }
                }
                values
            }
            _ => return None,
        };
        result.sort_unstable();
        result.dedup();
        (result.len() <= MAX_REQUESTS).then_some(result)
    }
}

impl<'a> Visit<'a> for Aliases<'a> {
    fn visit_variable_declaration(&mut self, declaration: &VariableDeclaration<'a>) {
        if declaration.kind == VariableDeclarationKind::Const {
            for declaration in &declaration.declarations {
                if let BindingPattern::BindingIdentifier(binding) = &declaration.id
                    && let Some(initializer) = &declaration.init
                {
                    self.initializers.insert(
                        binding.symbol_id.get().expect("semantic ran"),
                        self.alloc(initializer),
                    );
                }
            }
        }
        walk::walk_variable_declaration(self, declaration);
    }
}

fn join(left: Vec<String>, right: &[String]) -> Option<Vec<String>> {
    if left.len().checked_mul(right.len())? > MAX_REQUESTS {
        return None;
    }
    Some(
        left.iter()
            .flat_map(|prefix| {
                right.iter().map(move |suffix| {
                    let mut value = prefix.clone();
                    value.push_str(suffix);
                    value
                })
            })
            .collect(),
    )
}
