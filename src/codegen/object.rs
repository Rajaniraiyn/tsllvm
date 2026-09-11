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
use super::{argument_to_expression, expect_num, Gen, Val, ValKind};

/// Lower `{...}` to `(struct ptr, shape id)`.
pub(crate) fn lower_literal<'ctx>(
    gen: &mut Gen<'ctx>,
    obj: &ObjectExpression<'_>,
) -> Result<(PointerValue<'ctx>, u32)> {
    // (name, value) in order; duplicates overwrite in place.
    let mut names: Vec<String> = Vec::new();
    let mut vals: Vec<Val<'ctx>> = Vec::new();
    for prop in obj.properties.iter() {
        match prop {
            ObjectPropertyKind::SpreadProperty(s) => {
                // `{...src}`: copy every field (later keys still win).
                let (sptr, sid) = match gen.compile_expression(&s.argument)? {
                    Val::Obj { ptr, shape } => (ptr, shape),
                    Val::Num(_) => anyhow::bail!("cannot spread a number"),
                    Val::Arr(_) => anyhow::bail!("cannot spread an array into an object (use [...a])"),
                    Val::Str(_) => anyhow::bail!("cannot spread a string into an object (indices planned)"),
                    Val::Func(_) => anyhow::bail!("function value not supported here"),
                };
                let sshape = gen.shapes[sid as usize].clone();
                let sty = sshape.llvm_ty(gen);
                for (i, f) in sshape.fields.iter().enumerate() {
                    let fp = shape::field_ptr(gen, sty, sptr, i as u32, "spread.load")?;
                    let v = load_field_value(gen, &f.name, fp, f.kind, f.shape)?;
                    upsert(&mut names, &mut vals, f.name.clone(), v)?;
                }
                continue;
            }
            ObjectPropertyKind::ObjectProperty(p) => {
                if p.computed {
                    anyhow::bail!("computed keys unsupported in V0 (use literal names)");
                }
                if p.method || p.kind != oxc_ast::ast::PropertyKind::Init {
                    anyhow::bail!("object methods/getters unsupported in V0 (use classes)");
                }
                let name = shape::prop_name(&p.key)?;
                let v = gen.compile_expression(&p.value)?;
                upsert(&mut names, &mut vals, name, v)?;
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
                    Val::Str(_) => ValKind::Str,
                    Val::Func(_) => ValKind::Func,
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
            Val::Arr(p) | Val::Obj { ptr: p, .. } | Val::Str(p) | Val::Func(p) => {
                gen.builder
                    .build_store(fp, *p)
                    .map_err(|e| anyhow!("field store: {e:?}"))?;
            }
        }
    }
    gen.shapes.push(shape);
    Ok((base, shape_id))
}

/// Insert or overwrite a literal field (monomorphic: kind changes bail).
fn upsert<'ctx>(
    names: &mut Vec<String>,
    vals: &mut Vec<Val<'ctx>>,
    name: String,
    v: Val<'ctx>,
) -> Result<()> {
    fn kind_of(v: &Val<'_>) -> ValKind {
        match v {
            Val::Num(_) => ValKind::Num,
            Val::Arr(_) => ValKind::Arr,
            Val::Obj { .. } => ValKind::Obj,
            Val::Str(_) => ValKind::Str,
            Val::Func(_) => ValKind::Func,
        }
    }
    match names.iter().position(|n| n == &name) {
        Some(i) => {
            if kind_of(&vals[i]) != kind_of(&v) {
                anyhow::bail!("spread kind conflict on `{name}` (monomorphic fields)");
            }
            vals[i] = v;
        }
        None => {
            names.push(name);
            vals.push(v);
        }
    }
    Ok(())
}

/// Load one field value by kind (shared by literal spread + loads).
fn load_field_value<'ctx>(
    gen: &mut Gen<'ctx>,
    name: &str,
    fp: PointerValue<'ctx>,
    kind: ValKind,
    shape: Option<u32>,
) -> Result<Val<'ctx>> {
    match kind {
        ValKind::Num => {
            let v = gen
                .builder
                .build_load(gen.context.f64_type(), fp, "spread.val")
                .map_err(|e| anyhow!("field load: {e:?}"))?;
            match v {
                BasicValueEnum::FloatValue(f) => Ok(Val::Num(f)),
                other => anyhow::bail!("field `{name}` is not f64: {other:?}"),
            }
        }
        ValKind::Arr | ValKind::Obj | ValKind::Str | ValKind::Func => {
            let v = gen
                .builder
                .build_load(
                    gen.context.ptr_type(inkwell::AddressSpace::default()),
                    fp,
                    "spread.ref",
                )
                .map_err(|e| anyhow!("field load: {e:?}"))?;
            match v {
                BasicValueEnum::PointerValue(p) => {
                    if kind == ValKind::Arr {
                        Ok(Val::Arr(p))
                    } else if kind == ValKind::Str {
                        Ok(Val::Str(p))
                    } else {
                        Ok(Val::Obj {
                            ptr: p,
                            shape: shape.ok_or_else(|| {
                                anyhow!("field `{name}` lost its shape (compiler bug)")
                            })?,
                        })
                    }
                }
                other => anyhow::bail!("field `{name}` is not ptr: {other:?}"),
            }
        }
    }
}
fn resolve<'ctx>(
    gen: &mut Gen<'ctx>,
    obj: &Expression<'_>,
) -> Result<(PointerValue<'ctx>, u32)> {
    match gen.compile_expression(obj)? {
        Val::Obj { ptr, shape } => Ok((ptr, shape)),
        Val::Num(_) => anyhow::bail!("cannot read fields of a number"),
        Val::Arr(_) => anyhow::bail!("arrays expose only .length (use a[i] for elements)"),
        Val::Str(_) => anyhow::bail!("strings expose only .length (methods need lowering)"),
        Val::Func(_) => anyhow::bail!("function value not supported here"),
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
        ValKind::Arr | ValKind::Obj | ValKind::Str | ValKind::Func => {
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
                    } else if kind == ValKind::Str {
                        Ok(Val::Str(p))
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
        Val::Arr(p) | Val::Obj { ptr: p, .. } | Val::Str(p) | Val::Func(p) => {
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
            ValKind::Func => {
                // Closures print by tag (no payload read needed).
                let fmt = gen
                    .builder
                    .build_global_string_ptr("[Function]", "fmt.obj.func")
                    .map_err(|e| anyhow!("fmt: {e:?}"))?;
                gen.builder
                    .build_call(printf, &[fmt.as_pointer_value().into()], "obj.func")
                    .map_err(|e| anyhow!("printf: {e:?}"))?;
            }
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
            ValKind::Str => {
                let v = gen
                    .builder
                    .build_load(
                        gen.context.ptr_type(inkwell::AddressSpace::default()),
                        fp,
                        "obj.str",
                    )
                    .map_err(|e| anyhow!("field load: {e:?}"))?;
                match v {
                    BasicValueEnum::PointerValue(p) => {
                        crate::codegen::strvals::print_str_value(gen, "", p, false)?;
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

/// `Object.assign(target, ...sources)`: copy every source field into
/// the target. Sources must fit the target's sealed shape (same field,
/// same kind) — otherwise the merge would silently change layouts.
/// Returns 0.0 (the target reference can't cross the f64 ABI).
pub(crate) fn lower_assign<'ctx>(
    gen: &mut Gen<'ctx>,
    args: &[oxc_ast::ast::Argument<'_>],
) -> Result<Val<'ctx>> {
    if args.is_empty() {
        anyhow::bail!("Object.assign needs a target");
    }
    let target = {
        let e = argument_to_expression(&args[0])?;
        match gen.compile_expression(e)? {
            Val::Obj { ptr, shape } => (ptr, shape),
            Val::Num(_) => anyhow::bail!("Object.assign target must be an object"),
            Val::Arr(_) => anyhow::bail!("Object.assign target must be an object"),
            Val::Str(_) => anyhow::bail!("Object.assign target must be an object"),
            Val::Func(_) => anyhow::bail!("function value not supported here"),
        }
    };
    let tshape = gen.shapes[target.1 as usize].clone();
    let tstruct = tshape.llvm_ty(gen);
    for (k, a) in args.iter().enumerate().skip(1) {
        let e = argument_to_expression(a)?;
        let (sptr, sid) = match gen.compile_expression(e)? {
            Val::Obj { ptr, shape } => (ptr, shape),
            _ => anyhow::bail!("Object.assign source {k} must be an object"),
        };
        let sshape = gen.shapes[sid as usize].clone();
        let sstruct = sshape.llvm_ty(gen);
        for (i, f) in sshape.fields.iter().enumerate() {
            let tidx = tshape.index(&f.name).ok_or_else(|| {
                anyhow!("Object.assign: `{}` not in target shape (sealed)", f.name)
            })?;
            if tshape.fields[tidx].kind != f.kind {
                anyhow::bail!("Object.assign: kind conflict on `{}`", f.name);
            }
            if f.kind == ValKind::Obj
                && tshape.fields[tidx].shape != f.shape
            {
                anyhow::bail!("Object.assign: shape conflict on `{}`", f.name);
            }
            let sp = shape::field_ptr(gen, sstruct, sptr, i as u32, "assign.src")?;
            let dp = shape::field_ptr(gen, tstruct, target.0, tidx as u32, "assign.dst")?;
            let slot_ty: inkwell::types::BasicTypeEnum<'ctx> = match f.kind {
                ValKind::Num => gen.context.f64_type().into(),
                ValKind::Arr | ValKind::Obj | ValKind::Str | ValKind::Func => gen
                    .context
                    .ptr_type(inkwell::AddressSpace::default())
                    .into(),
            };
            let v = gen
                .builder
                .build_load(slot_ty, sp, "assign.val")
                .map_err(|e| anyhow!("assign load: {e:?}"))?;
            gen.builder
                .build_store(dp, v)
                .map_err(|e| anyhow!("assign store: {e:?}"))?;
        }
    }
    Ok(Val::Num(gen.const_f64(0.0)))
}
