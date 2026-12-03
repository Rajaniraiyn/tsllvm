//! Primitive candidates for ahead-of-time dynamic function source.

use oxc_syntax::number::ToJsString;

use super::*;
use dynamic_function::{SourceCandidate, infer_string};

pub(in crate::codegen) enum StaticArgument {
    String(Vec<u16>),
    Undefined,
    Null,
    Boolean(bool),
    Number(f64),
    BigInt(String),
}

impl StaticArgument {
    pub(super) fn infer<'a>(
        expression: &'a Expression<'a>,
        depth: usize,
        resolve: &impl Fn(&IdentifierReference<'a>) -> Option<SourceCandidate<'a>>,
    ) -> Option<Self> {
        if depth >= 64 {
            return None;
        }
        Some(match unwrap(expression) {
            Expression::SequenceExpression(sequence) => {
                return Self::infer(sequence.expressions.last()?, depth + 1, resolve);
            }
            Expression::Identifier(id) => match resolve(id)? {
                SourceCandidate::Expression(init) => return Self::infer(init, depth + 1, resolve),
                SourceCandidate::String(units) => Self::String(units),
                SourceCandidate::Undefined => Self::Undefined,
            },
            Expression::NullLiteral(_) => Self::Null,
            Expression::BooleanLiteral(literal) => Self::Boolean(literal.value),
            Expression::NumericLiteral(literal) => Self::Number(literal.value),
            Expression::BigIntLiteral(literal) => Self::BigInt(literal.value.to_string()),
            Expression::UnaryExpression(unary)
                if matches!(
                    unary.operator,
                    UnaryOperator::UnaryPlus | UnaryOperator::UnaryNegation
                ) =>
            {
                let value = Self::infer(&unary.argument, depth + 1, resolve)?;
                match (unary.operator, value) {
                    (UnaryOperator::UnaryPlus, Self::Number(value)) => Self::Number(value),
                    (UnaryOperator::UnaryNegation, Self::Number(value)) => Self::Number(-value),
                    (UnaryOperator::UnaryNegation, Self::BigInt(value)) => {
                        let digits = if value == "0" {
                            value
                        } else if let Some(digits) = value.strip_prefix('-') {
                            digits.to_owned()
                        } else {
                            format!("-{value}")
                        };
                        Self::BigInt(digits)
                    }
                    _ => return None,
                }
            }
            _ => infer_string(expression, depth, resolve)?.map_or(Self::Undefined, Self::String),
        })
    }

    pub(super) fn source_text(&self) -> Option<String> {
        Some(match self {
            Self::String(units) => String::from_utf16(units).ok()?,
            Self::Undefined => "undefined".into(),
            Self::Null => "null".into(),
            Self::Boolean(value) => value.to_string(),
            Self::Number(value) => value.to_js_string(),
            Self::BigInt(decimal) => decimal.clone(),
        })
    }

    pub(super) fn constant(&self, g: &mut FnGen<'_, '_, '_>) -> String {
        match self {
            Self::String(units) => {
                let text = String::from_utf16(units).expect("validated dynamic source");
                g.string(text.as_bytes())
            }
            Self::Undefined => g.undefined(),
            Self::Null => g.bounded(dyn_op_name!(Null).into(), 4),
            Self::Boolean(value) => g.bounded(
                format!(
                    "{dyn_op_bool} {value}",
                    dyn_op_bool = crate::dyn_ops::DynOp::Bool
                ),
                5,
            ),
            Self::Number(value) => g.number(*value),
            Self::BigInt(decimal) => g.bigint_decimal(decimal),
        }
    }
}
