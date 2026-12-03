//! Closed-world JSON fast paths for primitive constants and fresh data records.

use std::borrow::Cow;

use serde_json::value::RawValue;

use super::*;
use crate::intrinsic_registry::internal_intrinsic;

enum JsonPrimitive {
    Null,
    Boolean(bool),
    Number(f64),
    String(String),
}

fn primitive(text: &RawValue) -> Option<JsonPrimitive> {
    match text.get() {
        "null" => Some(JsonPrimitive::Null),
        "true" => Some(JsonPrimitive::Boolean(true)),
        "false" => Some(JsonPrimitive::Boolean(false)),
        text if text.starts_with('"') => serde_json::from_str(text).ok().map(JsonPrimitive::String),
        text => text.parse().ok().map(JsonPrimitive::Number),
    }
}

fn parse_text<'a>(args: &'a [Argument<'_>]) -> Option<&'a RawValue> {
    let [Argument::StringLiteral(literal)] = args else {
        return None;
    };
    // Raw JSON preserves the decimal lexeme for Rust's correctly rounded
    // binary64 conversion, including negative zero and overflow.
    serde_json::from_slice(literal.value.as_bytes()).ok()
}

fn index(key: &[u8]) -> Option<u32> {
    let key = std::str::from_utf8(key).ok()?;
    let index = key.parse::<u32>().ok()?;
    (index != u32::MAX && key == index.to_string()).then_some(index)
}

impl FnGen<'_, '_, '_> {
    fn emit_json_primitive(&mut self, value: JsonPrimitive) -> String {
        match value {
            JsonPrimitive::Null => self.bounded(dyn_op_name!(Null).into(), 4),
            JsonPrimitive::Boolean(value) => self.bounded(
                format!(
                    "{dyn_op_bool} {value}",
                    dyn_op_bool = crate::dyn_ops::DynOp::Bool
                ),
                5,
            ),
            JsonPrimitive::Number(value) => self.number(value),
            JsonPrimitive::String(value) => self.string(value.as_bytes()),
        }
    }

    pub(super) fn specialize_json(
        &mut self,
        name: &str,
        args: &[Argument<'_>],
    ) -> Result<Option<String>> {
        if name == "parse" {
            return Ok(parse_text(args)
                .and_then(primitive)
                .map(|value| self.emit_json_primitive(value)));
        }
        let [Argument::ObjectExpression(object)] = args else {
            return Ok(None);
        };
        if name != "stringify" {
            return Ok(None);
        }

        let mut fields = Vec::new();
        for property in &object.properties {
            let ObjectPropertyKind::ObjectProperty(property) = property else {
                return Ok(None);
            };
            if property.kind != PropertyKind::Init
                || property.method
                || matches!(
                    unwrap(&property.value),
                    Expression::FunctionExpression(function) if function.id.is_none()
                )
                || matches!(
                    unwrap(&property.value),
                    Expression::ArrowFunctionExpression(_) | Expression::ClassExpression(_)
                )
                || !matches!(
                    property.key,
                    PropertyKey::StaticIdentifier(_)
                        | PropertyKey::StaticStringLiteral(_)
                        | PropertyKey::StaticNumericLiteral(_)
                        | PropertyKey::StringLiteral(_)
                        | PropertyKey::NumericLiteral(_)
                )
            {
                return Ok(None);
            }
            let key = property.key.static_name().expect("checked static key");
            if key == "toJSON" || key == "__proto__" {
                return Ok(None);
            }
            fields.push((key, &property.value));
        }

        // Evaluate all initializers in source order and keep the first insertion
        // position and last value for duplicate keys.
        let mut slots = HashMap::new();
        let mut entries: Vec<(Vec<u8>, String)> = Vec::new();
        for (key, expr) in fields {
            let key = key.as_js_str().as_bytes();
            let value = self.expr(expr)?;
            let next = entries.len();
            let slot = *slots.entry(key.to_vec()).or_insert(next);
            if slot == next {
                entries.push((key.to_vec(), value));
            } else {
                entries[slot].1 = value;
            }
        }
        entries.sort_by_key(|(key, _)| index(key).unwrap_or(u32::MAX));
        let mut operands = Vec::with_capacity(entries.len() * 2);
        for (key, value) in entries {
            operands.push(self.string(&key));
            operands.push(value);
        }
        Ok(Some(self.native_intrinsic_call(
            internal_intrinsic("json_stringify_record"),
            &operands,
        )))
    }

    pub(super) fn fold_json_member(&mut self, member: &MemberExpression<'_>) -> Option<String> {
        if self.observes_realm {
            return None;
        }
        let (object, key) = match member {
            MemberExpression::StaticMemberExpression(member) if !member.optional => (
                &member.object,
                Cow::Borrowed(member.property.name.as_str().as_bytes()),
            ),
            MemberExpression::ComputedMemberExpression(member) if !member.optional => {
                let key = match unwrap(&member.expression) {
                    Expression::StringLiteral(value) => Cow::Borrowed(value.value.as_bytes()),
                    Expression::NumericLiteral(value)
                        if value.value >= 0.0
                            && value.value < f64::from(u32::MAX)
                            && value.value.fract() == 0.0 =>
                    {
                        Cow::Owned((value.value as u32).to_string().into_bytes())
                    }
                    _ => return None,
                };
                (&member.object, key)
            }
            _ => return None,
        };
        let Expression::CallExpression(call) = unwrap(object) else {
            return None;
        };
        let Expression::StaticMemberExpression(callee) = unwrap(&call.callee) else {
            return None;
        };
        let Expression::Identifier(owner) = unwrap(&callee.object) else {
            return None;
        };
        if call.optional
            || callee.optional
            || owner.name != "JSON"
            || callee.property.name != "parse"
            || self.symbol(owner).is_some()
        {
            return None;
        }
        let raw = parse_text(&call.arguments)?.get();
        let value = if raw.starts_with('{') {
            let fields: HashMap<String, &RawValue> = serde_json::from_str(raw).ok()?;
            primitive(fields.get(std::str::from_utf8(&key).ok()?)?)?
        } else if raw.starts_with('[') {
            let elements: Vec<&RawValue> = serde_json::from_str(raw).ok()?;
            if key.as_ref() == b"length" {
                JsonPrimitive::Number(elements.len() as f64)
            } else {
                primitive(elements.get(index(&key)? as usize)?)?
            }
        } else {
            return None;
        };
        Some(self.emit_json_primitive(value))
    }
}
