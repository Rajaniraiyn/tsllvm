//! Lower provably selected arms without requiring a value from the dead arm.
use super::*;

pub(super) fn boolean_literal(expr: &Expression<'_>) -> Option<bool> {
    match unwrap(expr) {
        Expression::BooleanLiteral(literal) => Some(literal.value),
        _ => None,
    }
}

pub(super) fn literal_short_circuit<'e, 'a>(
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

/// Types of globals supplied by the default Node host profile.
pub(super) fn node_global_type(name: &str) -> Option<&'static [u8]> {
    match name {
        "Temporal" | "WebAssembly" | "performance" | "crypto" | "navigator" => Some(b"object"),
        "structuredClone"
        | "fetch"
        | "URL"
        | "TextEncoder"
        | "TextDecoder"
        | "AbortController"
        | "AbortSignal"
        | "Event"
        | "EventTarget"
        | "atob"
        | "btoa"
        | "Blob"
        | "File"
        | "FormData"
        | "Headers"
        | "Request"
        | "Response"
        | "WebSocket"
        | "BroadcastChannel"
        | "MessageChannel"
        | "MessagePort"
        | "MessageEvent"
        | "DOMException"
        | "ReadableStream"
        | "WritableStream"
        | "TransformStream"
        | "CompressionStream"
        | "DecompressionStream"
        | "CustomEvent"
        | "Navigator" => Some(b"function"),
        _ => None,
    }
}

impl FnGen<'_, '_, '_> {
    /// A known condition whose evaluation has no observable effects.
    pub(super) fn static_condition(&self, expression: &Expression<'_>) -> Option<bool> {
        match unwrap(expression) {
            Expression::BooleanLiteral(literal) => Some(literal.value),
            Expression::NullLiteral(_) => Some(false),
            Expression::NumericLiteral(literal) => Some(literal.value != 0.0),
            Expression::BigIntLiteral(literal) => Some(literal.value != "0"),
            Expression::StringLiteral(literal) => Some(!literal.value.as_bytes().is_empty()),
            Expression::UnaryExpression(unary) if unary.operator == UnaryOperator::LogicalNot => {
                self.static_condition(&unary.argument).map(|value| !value)
            }
            Expression::BinaryExpression(binary) => self.static_typeof_comparison(binary),
            _ => None,
        }
    }

    fn static_typeof_comparison(&self, binary: &BinaryExpression<'_>) -> Option<bool> {
        let negate = match binary.operator {
            BinaryOperator::Equality | BinaryOperator::StrictEquality => false,
            BinaryOperator::Inequality | BinaryOperator::StrictInequality => true,
            _ => return None,
        };
        let (unary, literal) = match (unwrap(&binary.left), unwrap(&binary.right)) {
            (Expression::UnaryExpression(unary), Expression::StringLiteral(literal))
            | (Expression::StringLiteral(literal), Expression::UnaryExpression(unary)) => {
                (unary, literal)
            }
            _ => return None,
        };
        let Expression::Identifier(id) = unwrap(&unary.argument) else {
            return None;
        };
        let name = id.name.as_str();
        if unary.operator != UnaryOperator::Typeof
            || self.symbol(id).is_some()
            || self.has_realm_binding(name)
        {
            return None;
        }
        let kind = self.static_node_global_type(name)?;
        Some((kind == literal.value.as_bytes()) != negate)
    }

    pub(super) fn static_node_global_type(&self, name: &str) -> Option<&'static [u8]> {
        if self.reads_realm_globals()
            || self.m.has_dynamic_constructor
            || self.m.eval_entry.is_some()
            || self
                .m
                .linked
                .is_some_and(|link| !link.graph.ffi_link_paths.is_empty())
        {
            return None;
        }
        node_global_type(name)
    }
}
