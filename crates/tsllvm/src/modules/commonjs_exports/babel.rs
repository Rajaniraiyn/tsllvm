//! The Object.keys(...).forEach star reexport emitted by Babel.

use super::*;
use oxc_syntax::operator::LogicalOperator;

pub(super) fn binding<'s>(call: &'s CallExpression<'_>) -> Option<&'s str> {
    let keys = method(call, "forEach")?;
    let Expression::CallExpression(keys) = keys else {
        return None;
    };
    if !identifier(method(keys, "keys")?, "Object") {
        return None;
    }
    let [source] = keys.arguments.as_slice() else {
        return None;
    };
    let Expression::Identifier(source) = source.as_expression()? else {
        return None;
    };
    let [callback] = call.arguments.as_slice() else {
        return None;
    };
    let Expression::FunctionExpression(callback) = callback.as_expression()? else {
        return None;
    };
    if callback.r#async
        || callback.generator
        || callback.id.is_some()
        || callback.params.rest.is_some()
    {
        return None;
    }
    let [parameter] = callback.params.items.as_slice() else {
        return None;
    };
    let BindingPattern::BindingIdentifier(key) = &parameter.pattern else {
        return None;
    };
    let body = callback.body.as_ref()?;
    if parameter.initializer.is_some() || !body.directives.is_empty() {
        return None;
    }
    let name = source.name.as_str();
    let key = key.name.as_str();
    matches_body(&body.statements, name, key).then_some(name)
}

fn matches_body(body: &[Statement<'_>], source: &str, key: &str) -> bool {
    let [Statement::IfStatement(first), rest @ ..] = body else {
        return false;
    };
    if first.alternate.is_some() {
        return false;
    }
    if rest.is_empty() {
        return include_guard(&first.test, key) && publishes(&first.consequent, source, key);
    }
    let Some(test) = early_return(first) else {
        return false;
    };
    let Expression::LogicalExpression(test) = test else {
        return false;
    };
    if test.operator != LogicalOperator::Or
        || !compares_name(&test.left, key, "default", BinaryOperator::StrictEquality)
        || !compares_name(
            &test.right,
            key,
            "__esModule",
            BinaryOperator::StrictEquality,
        )
    {
        return false;
    }
    let mut remaining = rest;
    if let [Statement::IfStatement(own), rest @ ..] = remaining
        && early_return(own).is_some_and(|test| has_own_key(test, key, false))
    {
        remaining = rest;
    }
    if let [Statement::IfStatement(duplicate), rest @ ..] = remaining
        && early_return(duplicate).is_some_and(|test| duplicate_export(test, source, key))
    {
        remaining = rest;
    }
    matches!(remaining, [last] if publishes(last, source, key))
}

fn early_return<'s, 'a>(statement: &'s IfStatement<'a>) -> Option<&'s Expression<'a>> {
    (statement.alternate.is_none()
        && matches!(&statement.consequent, Statement::ReturnStatement(ret) if ret.argument.is_none()))
    .then_some(&statement.test)
}

fn method<'s, 'a>(call: &'s CallExpression<'a>, name: &str) -> Option<&'s Expression<'a>> {
    let Expression::StaticMemberExpression(member) = &call.callee else {
        return None;
    };
    (!call.optional && !member.optional && member.property.name == name).then_some(&member.object)
}

fn compares_name(test: &Expression<'_>, key: &str, name: &str, op: BinaryOperator) -> bool {
    matches!(test, Expression::BinaryExpression(cmp) if cmp.operator == op
        && identifier(&cmp.left, key) && string_literal(&cmp.right) == Some(name))
}

fn include_guard(test: &Expression<'_>, key: &str) -> bool {
    let (test, additional) = match test {
        Expression::LogicalExpression(and) if and.operator == LogicalOperator::And => {
            (&and.left, Some(&and.right))
        }
        test => (test, None),
    };
    compares_name(test, key, "default", BinaryOperator::StrictInequality)
        && additional.is_none_or(|test| {
            matches!(test, Expression::UnaryExpression(expr) if expr.operator.is_not()
                && has_own_key(&expr.argument, key, true))
        })
}

fn has_own_key(test: &Expression<'_>, key: &str, allow_member: bool) -> bool {
    let Expression::CallExpression(call) = test else {
        return false;
    };
    if let [argument] = call.arguments.as_slice() {
        return allow_member
            && matches!(
                method(call, "hasOwnProperty"),
                Some(Expression::Identifier(_))
            )
            && argument
                .as_expression()
                .is_some_and(|arg| identifier(arg, key));
    }
    let [owner, argument] = call.arguments.as_slice() else {
        return false;
    };
    let Some(Expression::StaticMemberExpression(member)) = method(call, "call") else {
        return false;
    };
    let object = &member.object;
    !member.optional
        && member.property.name == "hasOwnProperty"
        && (identifier(object, "Object")
            || matches!(object, Expression::StaticMemberExpression(proto) if !proto.optional
                && proto.property.name == "prototype" && identifier(&proto.object, "Object")))
        && matches!(owner.as_expression(), Some(Expression::Identifier(_)))
        && argument
            .as_expression()
            .is_some_and(|arg| identifier(arg, key))
}

fn duplicate_export(test: &Expression<'_>, source: &str, key: &str) -> bool {
    let Expression::LogicalExpression(test) = test else {
        return false;
    };
    test.operator == LogicalOperator::And
        && matches!(&test.left, Expression::BinaryExpression(has) if has.operator == BinaryOperator::In
            && identifier(&has.left, key) && exports_object(&has.right))
        && matches!(&test.right, Expression::BinaryExpression(cmp) if cmp.operator == BinaryOperator::StrictEquality
            && matches!(&cmp.left, Expression::ComputedMemberExpression(member)
                if !member.optional && exports_object(&member.object) && identifier(&member.expression, key))
            && source_member(&cmp.right, source, key))
}

fn source_member(value: &Expression<'_>, source: &str, key: &str) -> bool {
    matches!(value, Expression::ComputedMemberExpression(member) if !member.optional
        && identifier(&member.object, source) && identifier(&member.expression, key))
}

fn publishes(statement: &Statement<'_>, source: &str, key: &str) -> bool {
    let Statement::ExpressionStatement(statement) = statement else {
        return false;
    };
    match &statement.expression {
        Expression::AssignmentExpression(assignment) => {
            assignment.operator == AssignmentOperator::Assign
                && matches!(&assignment.left, AssignmentTarget::ComputedMemberExpression(member)
                    if !member.optional && exports_object(&member.object) && identifier(&member.expression, key))
                && source_member(&assignment.right, source, key)
        }
        Expression::CallExpression(call) => publishes_getter(call, source, key),
        _ => false,
    }
}

fn publishes_getter(call: &CallExpression<'_>, source: &str, key: &str) -> bool {
    if !method(call, "defineProperty").is_some_and(|object| identifier(object, "Object")) {
        return false;
    }
    let [target, name, desc] = call.arguments.as_slice() else {
        return false;
    };
    if !target.as_expression().is_some_and(exports_object)
        || !name.as_expression().is_some_and(|arg| identifier(arg, key))
    {
        return false;
    }
    let Some(Expression::ObjectExpression(desc)) = desc.as_expression() else {
        return false;
    };
    let [
        ObjectPropertyKind::ObjectProperty(flag),
        ObjectPropertyKind::ObjectProperty(get),
    ] = desc.properties.as_slice()
    else {
        return false;
    };
    if !matches!(&flag.key, PropertyKey::StaticIdentifier(name) if name.name == "enumerable")
        || !matches!(&flag.value, Expression::BooleanLiteral(value) if value.value)
        || !matches!(&get.key, PropertyKey::StaticIdentifier(name) if name.name == "get")
        || get.kind != PropertyKind::Init
    {
        return false;
    }
    returned_expression(&get.value).is_some_and(|value| source_member(value, source, key))
}
