//! Compile literal node:ffi signatures into native wrapper descriptors.

use crate::modules::LinkedBinding;

use super::*;

fn properties<'p, 'a>(
    expression: &'p Expression<'a>,
) -> Option<impl Iterator<Item = Option<(&'p str, &'p Expression<'a>)>>> {
    let Expression::ObjectExpression(object) = unwrap(expression) else {
        return None;
    };
    Some(object.properties.iter().map(|property| {
        let ObjectPropertyKind::ObjectProperty(property) = property else {
            return None;
        };
        if property.method || property.kind != PropertyKind::Init {
            return None;
        }
        match &property.key {
            PropertyKey::StaticIdentifier(key) => Some((key.name.as_str(), &property.value)),
            PropertyKey::StaticStringLiteral(key) => Some((key.value.as_str()?, &property.value)),
            _ => None,
        }
    }))
}

enum SignatureError {
    Dynamic,
    Type(String),
    Value(String),
}

type SignatureResult<T> = std::result::Result<T, SignatureError>;

fn literal_primitive(expression: &Expression<'_>) -> bool {
    matches!(
        unwrap(expression),
        Expression::StringLiteral(_)
            | Expression::NumericLiteral(_)
            | Expression::BooleanLiteral(_)
            | Expression::BigIntLiteral(_)
            | Expression::NullLiteral(_)
    )
}

fn signature_kind<'a>(
    expression: &Expression<'a>,
    label: &str,
    kind: &impl Fn(&Expression<'a>) -> Option<char>,
) -> SignatureResult<char> {
    if let Some(kind) = kind(expression) {
        return Ok(kind);
    }
    if let Expression::StringLiteral(value) = unwrap(expression) {
        let value = value.value.as_str().ok_or(SignatureError::Dynamic)?;
        let message = if value.contains('\0') {
            format!("{label} must not contain null bytes")
        } else {
            format!("Unsupported FFI type: {value}")
        };
        return Err(SignatureError::Value(message));
    }
    if literal_primitive(expression) {
        return Err(SignatureError::Type(format!("{label} must be a string")));
    }
    Err(SignatureError::Dynamic)
}

fn signature<'a>(
    expression: &Expression<'a>,
    name: &str,
    kind: &impl Fn(&Expression<'a>) -> Option<char>,
) -> SignatureResult<String> {
    if literal_primitive(expression) || matches!(unwrap(expression), Expression::ArrayExpression(_))
    {
        return Err(SignatureError::Type(format!(
            "Signature of function {name} must be an object"
        )));
    }
    let mut result = None;
    let mut arguments = None;
    for property in properties(expression).ok_or(SignatureError::Dynamic)? {
        let (key, value) = property.ok_or(SignatureError::Dynamic)?;
        match key {
            "return" if result.is_none() => result = Some(value),
            "arguments" if arguments.is_none() => arguments = Some(value),
            _ => return Err(SignatureError::Dynamic),
        }
    }
    // Explicit fields make the signature independent of Object.prototype.
    let (result, arguments) = result.zip(arguments).ok_or(SignatureError::Dynamic)?;
    let label = format!("Return value type of function {name}");
    let mut encoded = String::from(signature_kind(result, &label, kind)?);
    let Expression::ArrayExpression(array) = unwrap(arguments) else {
        return Err(if literal_primitive(arguments) {
            SignatureError::Type(format!(
                "Arguments list of function {name} must be an array"
            ))
        } else {
            SignatureError::Dynamic
        });
    };
    for (index, element) in array.elements.iter().enumerate() {
        let expression = element.as_expression().ok_or(SignatureError::Dynamic)?;
        let label = format!("Argument {index} of function {name}");
        let code = signature_kind(expression, &label, kind)?;
        if code == 'v' {
            return Err(SignatureError::Value(format!(
                "{label} must not be 'void'; use an empty array for no-argument functions"
            )));
        }
        encoded.push(code);
    }
    Ok(encoded)
}

fn definitions<'a>(
    expression: &Expression<'a>,
    kind: impl Fn(&Expression<'a>) -> Option<char>,
) -> Result<Vec<String>> {
    if literal_primitive(expression) || matches!(unwrap(expression), Expression::ArrayExpression(_))
    {
        return Ok(vec![mlir_str(
            b"!type:Functions signatures must be an object",
        )]);
    }
    let Some(properties) = properties(expression) else {
        return unsupported(expression.span(), "node:ffi dynamic function definitions");
    };
    let mut seen = std::collections::HashSet::new();
    let mut entries = Vec::new();
    for property in properties {
        let Some((name, value)) = property else {
            return unsupported(expression.span(), "node:ffi computed function definitions");
        };
        let mut bytes = name.bytes();
        if !bytes
            .next()
            .is_some_and(|b| b == b'_' || b.is_ascii_alphabetic())
            || !bytes.all(|b| b == b'_' || b.is_ascii_alphanumeric())
            || name == "__proto__"
            || !seen.insert(name)
        {
            return unsupported(value.span(), "node:ffi symbol key");
        }
        let entry = match signature(value, name, &kind) {
            Ok(encoded) => format!("{name}:{encoded}"),
            Err(SignatureError::Type(message)) => format!("!type:{message}"),
            Err(SignatureError::Value(message)) => format!("!value:{message}"),
            Err(SignatureError::Dynamic) => {
                return unsupported(value.span(), &format!("node:ffi signature for {name}"));
            }
        };
        entries.push(mlir_str(entry.as_bytes()));
    }
    Ok(entries)
}

impl FnGen<'_, '_, '_> {
    fn ffi_export(&self, binding: &LinkedBinding, name: &str) -> bool {
        let LinkedBinding::BuiltinExport(id, slot) = *binding else {
            return false;
        };
        let Some(linked) = self.m.linked else {
            return false;
        };
        let builtin = linked.graph.builtin_descriptor(id);
        builtin.name == "node:ffi" && builtin.exports.get(slot.wrapping_sub(1)) == Some(&name)
    }

    pub(super) fn ffi_dlopen_binding(&self, binding: &LinkedBinding) -> bool {
        self.ffi_export(binding, "dlopen")
    }

    fn ffi_kind(&self, expression: &Expression<'_>) -> Option<char> {
        match unwrap(expression) {
            Expression::StringLiteral(name) => {
                crate::intrinsic_registry::ffi_type(name.value.as_str()?)
            }
            Expression::StaticMemberExpression(member) if !member.optional => {
                let Expression::Identifier(identifier) = unwrap(&member.object) else {
                    return None;
                };
                if !self.ffi_export(self.import_binding(identifier)?, "types") {
                    return None;
                }
                // The named-only facade cannot replace the frozen constants object.
                crate::intrinsic_registry::ffi_type_constant(member.property.name.as_str())
            }
            _ => None,
        }
    }

    pub(super) fn call_ffi(&mut self, call: &CallExpression<'_>) -> Result<Option<String>> {
        let Expression::Identifier(identifier) = unwrap(&call.callee) else {
            return Ok(None);
        };
        let Some(binding @ LinkedBinding::BuiltinExport(id, slot)) =
            self.import_binding(identifier)
        else {
            return Ok(None);
        };
        if !self.ffi_dlopen_binding(binding) {
            return Ok(None);
        }
        if has_spread(&call.arguments) {
            return unsupported(call.span, "spread arguments to node:ffi dlopen");
        }
        let entries = match call.arguments.get(1) {
            Some(arg) => definitions(arg.as_expression().expect("no spread"), |expr| {
                self.ffi_kind(expr)
            })?,
            None => Vec::new(),
        };
        let graph = self.m.linked.expect("FFI import").graph;
        let linked = call.arguments.first().is_some_and(|arg| {
            let Some(Expression::StringLiteral(path)) = arg.as_expression().map(unwrap) else {
                return false;
            };
            path.value.as_str().is_some_and(|path| {
                !path.contains('\0') && graph.ffi_link_paths.iter().any(|entry| entry == path)
            })
        });
        let mode = if linked { " {linked}" } else { "" };
        let builtin = graph.builtin_descriptor(*id);
        let callee = self.op(builtin.access(*slot));
        let args = self.call_arguments(&call.arguments)?;
        let result = self.op(format!(
            "{dyn_op_ffi_open} {callee}({}) [{}]{mode}",
            args.join(", "),
            entries.join(", "),
            dyn_op_ffi_open = crate::dyn_ops::DynOp::FfiOpen
        ));
        self.check_builtin_exception(&result);
        Ok(Some(result))
    }
}
