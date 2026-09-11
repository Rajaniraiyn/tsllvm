//! Shapes: compile-time field layouts shared by objects and classes.
//!
//! The typed fast path (Perry/V8 hidden-class idea, minus runtime
//! transitions): when a shape is known at compile time, fields live at
//! fixed struct offsets — no hash lookup, no boxing. Shapes are sealed:
//! storing an undeclared field or a differently-kinded value is a
//! compile error, never a silent deopt. Dynamic shapes (computed keys,
//! `delete`, prototype chains) are future work with explicit errors.

use anyhow::{anyhow, Result};
use inkwell::types::{BasicTypeEnum, StructType};
use inkwell::values::PointerValue;
use inkwell::AddressSpace;
use oxc_ast::ast::{Expression, PropertyKey};

use super::{Gen, ValKind};

/// One field: name + storage kind (8-byte slot either way).
/// `shape` is `Some` for object-typed fields (nested shape id).
#[derive(Debug, Clone)]
pub(crate) struct Field {
    pub(crate) name: String,
    pub(crate) kind: ValKind,
    pub(crate) shape: Option<u32>,
}

/// Field layout. `class` is `Some` for class instances (method dispatch).
#[derive(Debug, Clone)]
pub(crate) struct Shape {
    pub(crate) fields: Vec<Field>,
    pub(crate) class: Option<String>,
}

impl Shape {
    pub(crate) fn index(&self, name: &str) -> Option<usize> {
        self.fields.iter().position(|f| f.name == name)
    }

    /// LLVM struct type: `double` slots for numbers, opaque pointers else.
    pub(crate) fn llvm_ty<'ctx>(&self, gen: &Gen<'ctx>) -> StructType<'ctx> {
        let f64t: BasicTypeEnum<'ctx> = gen.context.f64_type().into();
        let ptr: BasicTypeEnum<'ctx> = gen
            .context
            .ptr_type(AddressSpace::default())
            .into();
        let slots: Vec<BasicTypeEnum<'ctx>> = self
            .fields
            .iter()
            .map(|f| match f.kind {
                ValKind::Num | ValKind::Func => f64t,
                ValKind::Arr | ValKind::Obj | ValKind::Str | ValKind::Func | ValKind::Func => ptr,
            })
            .collect();
        gen.context.struct_type(&slots, false)
    }
}

/// JS property name from a key (`{x}`, `{"x"}`, `{1}` → `"1"`).
pub(crate) fn prop_name(key: &PropertyKey<'_>) -> Result<String> {
    match key {
        PropertyKey::StaticIdentifier(id) => Ok(id.name.as_str().to_string()),
        PropertyKey::PrivateIdentifier(_) => {
            anyhow::bail!("private #fields unsupported in V0")
        }
        _ => match key.as_expression() {
            Some(Expression::StringLiteral(s)) => Ok(s.value.as_str().to_string()),
            Some(Expression::NumericLiteral(n)) => Ok(n.value.to_string()),
            _ => anyhow::bail!("computed keys unsupported in V0 (use literal names)"),
        },
    }
}

/// Syntactic value-kind inference (for class shape pre-scan, where the
/// value cannot be compiled yet). `params` are the in-scope constructor
/// parameter names (always `double`).
pub(crate) fn infer_kind(
    gen: &Gen<'_>,
    e: &Expression<'_>,
    params: &std::collections::HashSet<String>,
) -> Result<ValKind> {
    match e {
        Expression::NumericLiteral(_)
        | Expression::BooleanLiteral(_)
        | Expression::NullLiteral(_)
        | Expression::ParenthesizedExpression(_)
        | Expression::UnaryExpression(_)
        | Expression::BinaryExpression(_)
        | Expression::LogicalExpression(_)
        | Expression::CallExpression(_)
        | Expression::ConditionalExpression(_)
        | Expression::UpdateExpression(_)
        | Expression::AssignmentExpression(_) => Ok(ValKind::Num),
        Expression::ArrayExpression(_) => Ok(ValKind::Arr),
        Expression::Identifier(id) => {
            let name = id.name.as_str();
            if params.contains(name) {
                Ok(ValKind::Num)
            } else {
                match gen.vars.get(name) {
                    Some(slot) => Ok(slot.kind),
                    None => anyhow::bail!(
                        "cannot infer kind of `{name}` here — initialize fields with literals"
                    ),
                }
            }
        }
        _ => anyhow::bail!("field initializer too dynamic in V0 (use number/array literals)"),
    }
}

/// GEP to field `idx` of the shape struct.
pub(crate) fn field_ptr<'ctx>(
    gen: &Gen<'ctx>,
    shape_ty: StructType<'ctx>,
    base: PointerValue<'ctx>,
    idx: u32,
    what: &str,
) -> Result<PointerValue<'ctx>> {
    gen.builder
        .build_struct_gep(shape_ty, base, idx, what)
        .map_err(|e| anyhow!("{what} gep: {e:?}"))
}
