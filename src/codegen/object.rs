//! Object literals: `{x: 1, y: [2]}`.
//!
//! Lowered to heap structs via [`heap::ts_alloc`] with a sealed
//! [`Shape`]: field order = declaration order (last duplicate wins),
//! kinds from compiled values (nested objects/arrays fine). Stores to
//! undeclared fields or kind changes are compile errors — the price of
//! the fixed-offset fast path, stated up front instead of discovered
//! in a profiler.

use anyhow::{anyhow, Result};
use inkwell::values::{BasicValueEnum, PointerValue};
use oxc_ast::ast::{AssignmentOperator, Expression, ObjectExpression, ObjectPropertyKind};

use super::heap;
use super::shape::{self, Shape};
use super::{expect_num, Gen, Val, ValKind};

/// Lower `{...}` to `(struct ptr, shape id)`.
pub(crate) fn lower_literal<'ctx>(
    gen: &mut Gen<'ctx>,
    obj: &ObjectExpression<'_>,
) -> Result<(PointerValue<'ctx>, u32)> {
    // (name, value) in order; duplicates overwrite in place.
    let mut names: Vec<String> = Vec::new();
    let mut vals: Vec<Val<'ctx>> = Vec::new();
    for prop in obj.properties.iter() {
        let p = match prop {
            ObjectPropertyKind::ObjectProperty(p) => p,
            ObjectPropertyKind::SpreadProperty(_) => {
                anyhow::bail!("object spread unsupported in V0 (list fields explicitly)")
            }
        };
        if p.computed {
            anyhow::bail!("computed keys unsupported in V0 (use literal names)");
        }
        if p.method || p.kind != oxc_ast::ast::PropertyKind::Init {
            anyhow::bail!("object methods/getters unsupported in V0 (use classes)");
        }
        let name = shape::prop_name(&p.key)?;
        let v = gen.compile_expression(&p.value)?;
        match names.iter().position(|n| n == &name) {
            Some(i) => vals[i] = v,
            None => {
                names.push(name);
                vals.push(v);
            }
        }
    }

    let shape_id = gen.shapes.len() as u32;
    let shape = Shape {
        fields: names
            .iter()
            .zip(vals.iter())
            .map(|(n, v)| shape::Field {
                name: n.clone(),
                kind: match v {
                    Val::Num(_) => ValKind::Num,
                    Val::Arr(_) => ValKind::Arr,
                    Val::Obj { .. } => ValKind::Obj,
                },
                shape: match v {
                    Val::Obj { shape, .. } => Some(*shape),
                    _ => None,
                },
            })
            .collect(),
        class: None,
    };
    let struct_ty = shape.llvm_ty(gen);
    // Stack-promote when the destination is in-frame (autofree);
    // otherwise arena-allocate (escapes via this binding).
    let base = if gen.stack_ok {
        let b = gen.alloca_struct_entry(struct_ty, "obj.stack")?;
        gen.prune_notes.push(format!(
            "stack-promoted object ({} fields, autofree)",
            names.len()
        ));
        b
    } else {
        let size = struct_ty.size_of().expect("object struct is sized");
        let b = heap::ts_alloc(gen, size, "obj")?;
        gen.prune_notes.push(format!(
            "heap object allocated ({} fields)",
            names.len()
        ));
        b
    };

    for (i, v) in vals.iter().enumerate() {
        let fp = shape::field_ptr(gen, struct_ty, base, i as u32, "obj.field")?;
        match v {
            Val::Num(f) => {
                gen.builder
                    .build_store(fp, *f)
                    .map_err(|e| anyhow!("field store: {e:?}"))?;
            }
            Val::Arr(p) | Val::Obj { ptr: p, .. } => {
                gen.builder
                    .build_store(fp, *p)
                    .map_err(|e| anyhow!("field store: {e:?}"))?;
            }
        }
    }
    gen.shapes.push(shape);
    Ok((base, shape_id))
}

/// Resolve `(shape, field idx)` for an object-typed expression.
fn resolve<'ctx>(
    gen: &mut Gen<'ctx>,
    obj: &Expression<'_>,
) -> Result<(PointerValue<'ctx>, u32)> {
    match gen.compile_expression(obj)? {
        Val::Obj { ptr, shape } => Ok((ptr, shape)),
        Val::Num(_) => anyhow::bail!("cannot read fields of a number"),
        Val::Arr(_) => anyhow::bail!("arrays expose only .length (use a[i] for elements)"),
    }
}

/// Lower `o.x` (field load).
pub(crate) fn lower_load<'ctx>(
    gen: &mut Gen<'ctx>,
    obj: &Expression<'_>,
    prop: &str,
) -> Result<Val<'ctx>> {
    let (base, shape_id) = resolve(gen, obj)?;
    lower_load_by_ptr(gen, base, shape_id, prop)
}

/// Field load from a known base (shared with `?.`, which pre-checks null).
pub(crate) fn lower_load_by_ptr<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    shape_id: u32,
    prop: &str,
) -> Result<Val<'ctx>> {
    let shape = gen.shapes[shape_id as usize].clone();
    let idx = shape.index(prop).ok_or_else(|| {
        anyhow!("no field `{prop}` (sealed shape: {})", shape.fields.iter().map(|f| f.name.clone()).collect::<Vec<_>>().join(", "))
    })?;
    let struct_ty = shape.llvm_ty(gen);
    let fp = shape::field_ptr(gen, struct_ty, base, idx as u32, "obj.load")?;
    let kind = shape.fields[idx].kind;
    match kind {
        ValKind::Num => {
            let v = gen
                .builder
                .build_load(gen.context.f64_type(), fp, "obj.val")
                .map_err(|e| anyhow!("field load: {e:?}"))?;
            match v {
                BasicValueEnum::FloatValue(f) => Ok(Val::Num(f)),
                other => anyhow::bail!("field `{prop}` is not f64: {other:?}"),
            }
        }
        ValKind::Arr | ValKind::Obj => {
            let v = gen
                .builder
                .build_load(
                    gen.context.ptr_type(inkwell::AddressSpace::default()),
                    fp,
                    "obj.ref",
                )
                .map_err(|e| anyhow!("field load: {e:?}"))?;
            match v {
                BasicValueEnum::PointerValue(p) => {
                    // Explicit nil-safety: uninitialized (zero-filled)
                    // reference fields trap instead of segfaulting.
                    heap::check_nonnull(gen, p, "null field dereference")?;
                    if kind == ValKind::Arr {
                        Ok(Val::Arr(p))
                    } else {
                        // Nested shape travels in the parent shape.
                        let nested = shape.fields[idx].shape.ok_or_else(|| {
                            anyhow!("field `{prop}` lost its shape (compiler bug)")
                        })?;
                        Ok(Val::Obj { ptr: p, shape: nested })
                    }
                }
                other => anyhow::bail!("field `{prop}` is not ptr: {other:?}"),
            }
        }
    }
}

/// Lower `o.x = v` / `o.x <op>= v` (existing sealed fields only).
/// Returns the stored value.
pub(crate) fn lower_store<'ctx>(
    gen: &mut Gen<'ctx>,
    obj: &Expression<'_>,
    prop: &str,
    op: AssignmentOperator,
    rhs: &Expression<'_>,
) -> Result<Val<'ctx>> {
    let (base, shape_id) = resolve(gen, obj)?;
    let shape = gen.shapes[shape_id as usize].clone();
    let idx = shape.index(prop).ok_or_else(|| {
        anyhow!("no field `{prop}` — sealed shapes cannot grow in V0")
    })?;
    let kind = shape.fields[idx].kind;
    let new_v = match (kind, op) {
        (ValKind::Num, AssignmentOperator::Assign) => {
            Val::Num(expect_num(gen.with_stack_hint(false, |g| g.compile_expression(rhs))?, "rhs")?)
        }
        (ValKind::Num, _) => {
            let cur = match lower_load(gen, obj, prop)? {
                Val::Num(f) => f,
                _ => unreachable!("kind checked"),
            };
            let rhs_v = expect_num(gen.with_stack_hint(false, |g| g.compile_expression(rhs))?, "rhs")?;
            Val::Num(match op {
                AssignmentOperator::Addition => gen
                    .builder
                    .build_float_add(cur, rhs_v, "fldadd")
                    .map_err(|e| anyhow!("+=: {e:?}"))?,
                AssignmentOperator::Subtraction => gen
                    .builder
                    .build_float_sub(cur, rhs_v, "fldsub")
                    .map_err(|e| anyhow!("-=: {e:?}"))?,
                AssignmentOperator::Multiplication => gen
                    .builder
                    .build_float_mul(cur, rhs_v, "fldmul")
                    .map_err(|e| anyhow!("*=: {e:?}"))?,
                AssignmentOperator::Division => gen
                    .builder
                    .build_float_div(cur, rhs_v, "flddiv")
                    .map_err(|e| anyhow!("/=: {e:?}"))?,
                AssignmentOperator::Remainder => gen
                    .builder
                    .build_float_rem(cur, rhs_v, "fldrem")
                    .map_err(|e| anyhow!("%=: {e:?}"))?,
                _ => anyhow::bail!("unsupported field assignment operator: {op:?}"),
            })
        }
        (ValKind::Arr, AssignmentOperator::Assign) => match gen.with_stack_hint(false, |g| g.compile_expression(rhs))? {
            Val::Arr(p) => Val::Arr(p),
            _ => anyhow::bail!("cannot store number in array field `{prop}`"),
        },
        (ValKind::Obj, AssignmentOperator::Assign) => match gen.with_stack_hint(false, |g| g.compile_expression(rhs))? {
            Val::Obj {
                ptr,
                shape: rhs_shape,
            } => {
                let want = shape.fields[idx].shape;
                if Some(rhs_shape) != want {
                    anyhow::bail!("shape mismatch storing field `{prop}` (monomorphic fields)");
                }
                Val::Obj {
                    ptr,
                    shape: rhs_shape,
                }
            }
            _ => anyhow::bail!("cannot store number in object field `{prop}`"),
        },
        _ => anyhow::bail!("compound assignment on reference field `{prop}` unsupported"),
    };
    let struct_ty = shape.llvm_ty(gen);
    let fp = shape::field_ptr(gen, struct_ty, base, idx as u32, "obj.store")?;
    match new_v {
        Val::Num(f) => {
            gen.builder
                .build_store(fp, f)
                .map_err(|e| anyhow!("field store: {e:?}"))?;
        }
        Val::Arr(p) | Val::Obj { ptr: p, .. } => {
            gen.builder
                .build_store(fp, p)
                .map_err(|e| anyhow!("field store: {e:?}"))?;
        }
    }
    Ok(new_v)
}

/// Print `{k: v, ...}` (recurses into nested objects/arrays).
pub(crate) fn print_obj<'ctx>(
    gen: &mut Gen<'ctx>,
    prefix: &str,
    base: PointerValue<'ctx>,
    shape_id: u32,
    last: bool,
) -> Result<()> {
    let printf = gen.printf_fn();
    let shape = gen.shapes[shape_id as usize].clone();
    let open = gen
        .builder
        .build_global_string_ptr(format!("{prefix}{{").as_str(), "fmt.obj.open")
        .map_err(|e| anyhow!("fmt: {e:?}"))?;
    gen.builder
        .build_call(printf, &[open.as_pointer_value().into()], "obj.open")
        .map_err(|e| anyhow!("printf: {e:?}"))?;
    let struct_ty = shape.llvm_ty(gen);
    for (i, field) in shape.fields.iter().enumerate() {
        let fp = shape::field_ptr(gen, struct_ty, base, i as u32, "obj.print")?;
        let key_fmt = gen
            .builder
            .build_global_string_ptr(format!("{}: ", field.name).as_str(), "fmt.key")
            .map_err(|e| anyhow!("fmt: {e:?}"))?;
        gen.builder
            .build_call(
                printf,
                &[key_fmt.as_pointer_value().into()],
                "obj.key",
            )
            .map_err(|e| anyhow!("printf: {e:?}"))?;
        match field.kind {
            ValKind::Num => {
                let v = gen
                    .builder
                    .build_load(gen.context.f64_type(), fp, "obj.val")
                    .map_err(|e| anyhow!("field load: {e:?}"))?;
                let fmt = gen
                    .builder
                    .build_global_string_ptr("%g", "fmt.obj.num")
                    .map_err(|e| anyhow!("fmt: {e:?}"))?;
                gen.builder
                    .build_call(
                        printf,
                        &[fmt.as_pointer_value().into(), v.into()],
                        "obj.num",
                    )
                    .map_err(|e| anyhow!("printf: {e:?}"))?;
            }
            ValKind::Arr => {
                let v = gen
                    .builder
                    .build_load(
                        gen.context.ptr_type(inkwell::AddressSpace::default()),
                        fp,
                        "obj.arr",
                    )
                    .map_err(|e| anyhow!("field load: {e:?}"))?;
                match v {
                    BasicValueEnum::PointerValue(p) => {
                        crate::codegen::array::print_array(gen, "", p, false)?;
                    }
                    other => anyhow::bail!("field `{}` is not ptr: {other:?}", field.name),
                }
            }
            ValKind::Obj => {
                let v = gen
                    .builder
                    .build_load(
                        gen.context.ptr_type(inkwell::AddressSpace::default()),
                        fp,
                        "obj.nested",
                    )
                    .map_err(|e| anyhow!("field load: {e:?}"))?;
                match v {
                    BasicValueEnum::PointerValue(p) => {
                        let nested = field.shape.ok_or_else(|| {
                            anyhow!("field `{}` lost its shape (compiler bug)", field.name)
                        })?;
                        print_obj(gen, "", p, nested, false)?;
                    }
                    other => anyhow::bail!("field `{}` is not ptr: {other:?}", field.name),
                }
            }
        }
        let tail = if i + 1 == shape.fields.len() {
            if last { "}\n" } else { "} " }
        } else {
            ", "
        };
        let fmt = gen
            .builder
            .build_global_string_ptr(tail, "fmt.obj.sep")
            .map_err(|e| anyhow!("fmt: {e:?}"))?;
        gen.builder
            .build_call(printf, &[fmt.as_pointer_value().into()], "obj.sep")
            .map_err(|e| anyhow!("printf: {e:?}"))?;
    }
    if shape.fields.is_empty() {
        let tail = if last { "}\n" } else { "} " };
        let fmt = gen
            .builder
            .build_global_string_ptr(tail, "fmt.obj.empty")
            .map_err(|e| anyhow!("fmt: {e:?}"))?;
        gen.builder
            .build_call(printf, &[fmt.as_pointer_value().into()], "obj.empty")
            .map_err(|e| anyhow!("printf: {e:?}"))?;
    }
    Ok(())
}
