//! `number[]`: arena-allocated, bounds-checked heap arrays.
//!
//! Representation: heap struct `{ len: i64, data: ptr }`, referenced by
//! an opaque pointer. Struct and backing store both come from
//! [`heap::ts_alloc`] (one interception point for the future GC).
//! Variables hold the struct pointer; every index is checked
//! (`0 <= i < len`, integer-exact) and traps otherwise — Zig-style
//! safety with zero collector involvement.
//!
//! V0 limits: `number` elements only, fixed size (no `push`), arrays are
//! not yet passable as function arguments or returnable.

use anyhow::{anyhow, Result};
use inkwell::types::StructType;
use inkwell::values::{FloatValue, IntValue, PointerValue};
use inkwell::{AddressSpace, FloatPredicate, IntPredicate};
use oxc_ast::ast::{ArrayExpression, AssignmentOperator, ComputedMemberExpression, Expression};

use super::heap;
use super::{Gen, Val, expect_num};

/// `{ len: i64, data: ptr }`.
pub(crate) fn struct_ty<'ctx>(gen: &Gen<'ctx>) -> StructType<'ctx> {
    gen.context.struct_type(
        &[
            gen.context.i64_type().into(),
            gen.context.ptr_type(AddressSpace::default()).into(),
        ],
        false,
    )
}

/// Shared primitives (collections + loops reuse these — one code path).
/// Load the `len` field.
pub(crate) fn len_value<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    let st = struct_ty(gen);
    let len_p = gen
        .builder
        .build_struct_gep(st, base, 0, "len.p")
        .map_err(|e| anyhow!("len gep: {e:?}"))?;
    let len = gen
        .builder
        .build_load(gen.context.i64_type(), len_p, "len")
        .map_err(|e| anyhow!("len load: {e:?}"))?;
    match len {
        inkwell::values::BasicValueEnum::IntValue(v) => Ok(v),
        other => anyhow::bail!("array len is not i64: {other:?}"),
    }
}

/// Store the `len` field (internal mutation: `delete`/`clear`).
pub(crate) fn set_len<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    n: IntValue<'ctx>,
) -> Result<()> {
    let st = struct_ty(gen);
    let len_p = gen
        .builder
        .build_struct_gep(st, base, 0, "len.p")
        .map_err(|e| anyhow!("len gep: {e:?}"))?;
    gen.builder
        .build_store(len_p, n)
        .map_err(|e| anyhow!("len store: {e:?}"))?;
    Ok(())
}

/// Allocate struct + backing store for runtime `len` (`+8` slack bytes so
/// the data pointer is never null, branch-free).
/// Returns `(struct ptr, data ptr)` with `len` already stored.
pub(crate) fn alloc_array<'ctx>(
    gen: &mut Gen<'ctx>,
    len: IntValue<'ctx>,
) -> Result<(PointerValue<'ctx>, PointerValue<'ctx>)> {
    let i64t = gen.context.i64_type();
    let st = struct_ty(gen);
    let sptr = heap::ts_alloc(gen, st.size_of().expect("sized"), "arr")?;
    set_len(gen, sptr, len)?;
    let eight = i64t.const_int(8, false);
    let bytes = gen
        .builder
        .build_int_mul(len, eight, "arr.bytes")
        .map_err(|e| anyhow!("bytes mul: {e:?}"))?;
    let total = gen
        .builder
        .build_int_add(bytes, eight, "arr.total")
        .map_err(|e| anyhow!("bytes add: {e:?}"))?;
    let data = heap::ts_alloc(gen, total, "arr.data")?;
    let data_p = gen
        .builder
        .build_struct_gep(st, sptr, 1, "arr.data.p")
        .map_err(|e| anyhow!("data gep: {e:?}"))?;
    gen.builder
        .build_store(data_p, data)
        .map_err(|e| anyhow!("data store: {e:?}"))?;
    Ok((sptr, data))
}

/// Unchecked element load/store (caller guarantees range: internal loops
/// that already guard, e.g. `for-of`, set/map internals).
pub(crate) fn load_unchecked<'ctx>(
    gen: &mut Gen<'ctx>,
    data: PointerValue<'ctx>,
    idx: IntValue<'ctx>,
) -> Result<FloatValue<'ctx>> {
    let ep = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.f64_type(),
            data,
            &[idx],
            "arr.u.load",
        )
    }
    .map_err(|e| anyhow!("elem gep: {e:?}"))?;
    let v = gen
        .builder
        .build_load(gen.context.f64_type(), ep, "arr.u.val")
        .map_err(|e| anyhow!("elem load: {e:?}"))?;
    match v {
        inkwell::values::BasicValueEnum::FloatValue(f) => Ok(f),
        other => anyhow::bail!("array element is not f64: {other:?}"),
    }
}

/// Unchecked element store (see [`load_unchecked`]).
pub(crate) fn store_unchecked<'ctx>(
    gen: &mut Gen<'ctx>,
    data: PointerValue<'ctx>,
    idx: IntValue<'ctx>,
    v: FloatValue<'ctx>,
) -> Result<()> {
    let ep = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.f64_type(),
            data,
            &[idx],
            "arr.u.store",
        )
    }
    .map_err(|e| anyhow!("elem gep: {e:?}"))?;
    gen.builder
        .build_store(ep, v)
        .map_err(|e| anyhow!("elem store: {e:?}"))?;
    Ok(())
}

pub(crate) fn expect_arr<'ctx>(v: Val<'ctx>, ctx: &str) -> Result<PointerValue<'ctx>> {
    match v {
        Val::Arr(p) => Ok(p),
        Val::Num(_) => anyhow::bail!("{ctx}: expected number[], found number"),
        Val::Obj { .. } => anyhow::bail!("{ctx}: expected number[], found object"),
        Val::Str(_) => anyhow::bail!("{ctx}: expected number[], found string"),
        Val::Func(_) => anyhow::bail!("function value not supported here"),
    }
}

/// Lower `[e0, ...spread, e1]` to a heap struct pointer.
/// Spreads reuse the shared copy loop (one code path with collections).
pub(crate) fn lower_literal<'ctx>(
    gen: &mut Gen<'ctx>,
    arr: &ArrayExpression<'_>,
) -> Result<PointerValue<'ctx>> {
    enum Part<'ctx> {
        Num(FloatValue<'ctx>),
        Spread(PointerValue<'ctx>),
    }
    let mut parts: Vec<Part<'ctx>> = Vec::new();
    let mut vals: Vec<FloatValue<'ctx>> = Vec::new();
    let mut const_len: u64 = 0;
    let mut has_spread = false;
    for el in arr.elements.iter() {
        if let Some(e) = el.as_expression() {
            let f = expect_num(gen.compile_expression(e)?, "array element")?;
            parts.push(Part::Num(f));
            vals.push(f);
            const_len += 1;
        } else {
            match el {
                oxc_ast::ast::ArrayExpressionElement::SpreadElement(s) => {
                    let base = match gen.compile_expression(&s.argument)? {
                        Val::Arr(p) => p,
                        Val::Num(_) => {
                            anyhow::bail!("cannot spread a number (spread number[]/Set)")
                        }
                        Val::Obj { .. } => {
                            anyhow::bail!("cannot spread an object (spread number[]/Set)")
                        }
                        Val::Str(_) => {
                            anyhow::bail!("cannot spread a string (spread number[]/Set)")
                        }
                        Val::Func(_) => {
                            anyhow::bail!("cannot spread a function")
                        }
                    };
                    parts.push(Part::Spread(base));
                    has_spread = true;
                }
                _ => anyhow::bail!("holes unsupported in array literals"),
            }
        }
    }
    if !has_spread {
        return lower_literal_fast(gen, &vals, const_len);
    }

    // Runtime total = consts + Σ spread lens.
    let i64t = gen.context.i64_type();
    let mut total = i64t.const_int(const_len, false);
    for part in parts.iter() {
        if let Part::Spread(base) = part {
            let l = len_value(gen, *base)?;
            total = gen
                .builder
                .build_int_add(total, l, "spread.total")
                .map_err(|e| anyhow!("spread len: {e:?}"))?;
        }
    }
    let (sptr, data) = alloc_array(gen, total)?;

    // Fill with a running offset (entry-block slot, mem2reg-eligible).
    let off_ptr = gen.alloca_i64_entry("spread.off")?;
    gen.builder
        .build_store(off_ptr, i64t.const_zero())
        .map_err(|e| anyhow!("offset store: {e:?}"))?;
    let bump = |gen: &mut Gen<'ctx>| -> Result<IntValue<'ctx>> {
        let cur = gen
            .builder
            .build_load(i64t, off_ptr, "spread.cur")
            .map_err(|e| anyhow!("offset load: {e:?}"))?;
        let cur = match cur {
            inkwell::values::BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("offset is not i64: {other:?}"),
        };
        let next = gen
            .builder
            .build_int_add(cur, i64t.const_int(1, false), "spread.next")
            .map_err(|e| anyhow!("offset inc: {e:?}"))?;
        gen.builder
            .build_store(off_ptr, next)
            .map_err(|e| anyhow!("offset store: {e:?}"))?;
        Ok(cur)
    };
    for part in parts.iter() {
        match part {
            Part::Num(f) => {
                let at = bump(gen)?;
                store_unchecked(gen, data, at, *f)?;
            }
            Part::Spread(base) => {
                copy_into(gen, *base, data, off_ptr)?;
            }
        }
    }
    gen.prune_notes.push(format!(
        "heap number[] allocated ({const_len}+spread elems)"
    ));
    Ok(sptr)
}

/// Copy all of `src` into `dst` at running `off_ptr` (advances it).
pub(crate) fn copy_into<'ctx>(
    gen: &mut Gen<'ctx>,
    src: PointerValue<'ctx>,
    data: PointerValue<'ctx>,
    off_ptr: PointerValue<'ctx>,
) -> Result<()> {
    let i64t = gen.context.i64_type();
    let n = len_value(gen, src)?;
    let src_data = data_ptr(gen, src)?;
    let parent = gen.current_fn()?;
    let pre = gen.builder.get_insert_block().expect("in block");
    let header = gen.context.append_basic_block(parent, "spread.header");
    let body = gen.context.append_basic_block(parent, "spread.body");
    let exit = gen.context.append_basic_block(parent, "spread.exit");
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("spread loop: {e:?}"))?;
    gen.builder.position_at_end(header);
    let phi = gen
        .builder
        .build_phi(i64t, "spread.i")
        .map_err(|e| anyhow!("spread phi: {e:?}"))?;
    phi.add_incoming(&[(&i64t.const_zero(), pre)]);
    let i = match phi.as_basic_value() {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("spread counter is not i64: {other:?}"),
    };
    let more = gen
        .builder
        .build_int_compare(IntPredicate::ULT, i, n, "spread.more")
        .map_err(|e| anyhow!("spread cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(more, body, exit)
        .map_err(|e| anyhow!("spread br: {e:?}"))?;
    gen.builder.position_at_end(body);
    let el = load_unchecked(gen, src_data, i)?;
    let off = gen
        .builder
        .build_load(i64t, off_ptr, "spread.off")
        .map_err(|e| anyhow!("offset load: {e:?}"))?;
    let off = match off {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("offset is not i64: {other:?}"),
    };
    let at = gen
        .builder
        .build_int_add(off, i, "spread.at")
        .map_err(|e| anyhow!("spread add: {e:?}"))?;
    store_unchecked(gen, data, at, el)?;
    let next = gen
        .builder
        .build_int_add(i, i64t.const_int(1, false), "spread.next")
        .map_err(|e| anyhow!("spread inc: {e:?}"))?;
    phi.add_incoming(&[(&next, body)]);
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("spread back: {e:?}"))?;
    gen.builder.position_at_end(exit);
    // Recompute from memory (body values don't dominate the exit).
    let off0 = gen
        .builder
        .build_load(i64t, off_ptr, "spread.off0")
        .map_err(|e| anyhow!("offset load: {e:?}"))?;
    let off0 = match off0 {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("offset is not i64: {other:?}"),
    };
    let grown = gen
        .builder
        .build_int_add(off0, n, "spread.grown")
        .map_err(|e| anyhow!("spread add: {e:?}"))?;
    gen.builder
        .build_store(off_ptr, grown)
        .map_err(|e| anyhow!("offset store: {e:?}"))?;
    Ok(())
}

/// Fast path: all-constant literal (no spreads). Stack-promotes when
/// `stack_ok` (autofree: entry-block allocas die with the frame).
fn lower_literal_fast<'ctx>(
    gen: &mut Gen<'ctx>,
    vals: &[FloatValue<'ctx>],
    len: u64,
) -> Result<PointerValue<'ctx>> {
    let i64t = gen.context.i64_type();
    let st = struct_ty(gen);

    let (sptr, data) = if gen.stack_ok {
        let sptr = gen.alloca_struct_entry(st, "arr.stack")?;
        let data = gen.alloca_data_entry(len, "arr.data.stack")?;
        let len_p = gen
            .builder
            .build_struct_gep(st, sptr, 0, "arr.len.p")
            .map_err(|e| anyhow!("len gep: {e:?}"))?;
        gen.builder
            .build_store(len_p, i64t.const_int(len, false))
            .map_err(|e| anyhow!("len store: {e:?}"))?;
        let data_p = gen
            .builder
            .build_struct_gep(st, sptr, 1, "arr.data.p")
            .map_err(|e| anyhow!("data gep: {e:?}"))?;
        gen.builder
            .build_store(data_p, data)
            .map_err(|e| anyhow!("data store: {e:?}"))?;
        gen.prune_notes
            .push(format!("stack-promoted number[] ({len} elems, autofree)"));
        (sptr, data)
    } else {
        let struct_size = st.size_of().expect("array struct is sized");
        let sptr = heap::ts_alloc(gen, struct_size, "arr")?;

        let len_p = gen
            .builder
            .build_struct_gep(st, sptr, 0, "arr.len.p")
            .map_err(|e| anyhow!("len gep: {e:?}"))?;
        gen.builder
            .build_store(len_p, i64t.const_int(len, false))
            .map_err(|e| anyhow!("len store: {e:?}"))?;

        // Data store (min 8 bytes so the pointer is never null).
        let nbytes = len.saturating_mul(8).max(8);
        let data = heap::ts_alloc(gen, i64t.const_int(nbytes, false), "arr.data")?;
        let data_p = gen
            .builder
            .build_struct_gep(st, sptr, 1, "arr.data.p")
            .map_err(|e| anyhow!("data gep: {e:?}"))?;
        gen.builder
            .build_store(data_p, data)
            .map_err(|e| anyhow!("data store: {e:?}"))?;
        gen.prune_notes
            .push(format!("heap number[] allocated ({len} elems)"));
        (sptr, data)
    };

    let f64t = gen.context.f64_type();
    for (i, v) in vals.iter().enumerate() {
        let ep = unsafe {
            gen.builder.build_in_bounds_gep(
                f64t,
                data,
                &[i64t.const_int(i as u64, false)],
                "arr.el",
            )
        }
        .map_err(|e| anyhow!("elem gep: {e:?}"))?;
        gen.builder
            .build_store(ep, *v)
            .map_err(|e| anyhow!("elem store: {e:?}"))?;
    }
    Ok(sptr)
}

/// Checked index: traps on negative / OOB / fractional. Returns `i64`.
fn checked_index<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    idx_f: FloatValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    let i64t = gen.context.i64_type();
    let st = struct_ty(gen);
    let len_p = gen
        .builder
        .build_struct_gep(st, base, 0, "len.p")
        .map_err(|e| anyhow!("len gep: {e:?}"))?;
    let len = gen
        .builder
        .build_load(i64t, len_p, "len")
        .map_err(|e| anyhow!("len load: {e:?}"))?;
    let len = match len {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("array len is not i64: {other:?}"),
    };

    // 1. idx >= 0 (checked BEFORE float→int, which is UB on negatives).
    let zero = gen.context.f64_type().const_float(0.0);
    let nonneg = gen
        .builder
        .build_float_compare(FloatPredicate::OGE, idx_f, zero, "idx.nonneg")
        .map_err(|e| anyhow!("idx check: {e:?}"))?;
    heap::trap_unless(gen, nonneg, "negative index")?;

    // 2. truncate + exactness (1.5 traps — no silent JS-style coercion).
    let idx_i = gen
        .builder
        .build_float_to_unsigned_int(idx_f, i64t, "idx.i")
        .map_err(|e| anyhow!("idx cvt: {e:?}"))?;
    let back = gen
        .builder
        .build_unsigned_int_to_float(idx_i, gen.context.f64_type(), "idx.back")
        .map_err(|e| anyhow!("idx back: {e:?}"))?;
    let exact = gen
        .builder
        .build_float_compare(FloatPredicate::OEQ, back, idx_f, "idx.exact")
        .map_err(|e| anyhow!("idx check: {e:?}"))?;

    // 3. idx < len.
    let len_f = gen
        .builder
        .build_unsigned_int_to_float(len, gen.context.f64_type(), "len.f")
        .map_err(|e| anyhow!("len cvt: {e:?}"))?;
    let in_range = gen
        .builder
        .build_float_compare(FloatPredicate::OLT, idx_f, len_f, "idx.range")
        .map_err(|e| anyhow!("idx check: {e:?}"))?;
    let ok = gen
        .builder
        .build_and(exact, in_range, "idx.ok")
        .map_err(|e| anyhow!("idx check: {e:?}"))?;
    heap::trap_unless(gen, ok, "index out of bounds")?;
    Ok(idx_i)
}

/// Load the data pointer field.
pub(crate) fn data_ptr<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
) -> Result<PointerValue<'ctx>> {
    let st = struct_ty(gen);
    let data_p = gen
        .builder
        .build_struct_gep(st, base, 1, "data.p")
        .map_err(|e| anyhow!("data gep: {e:?}"))?;
    let data = gen
        .builder
        .build_load(gen.context.ptr_type(AddressSpace::default()), data_p, "data")
        .map_err(|e| anyhow!("data load: {e:?}"))?;
    match data {
        inkwell::values::BasicValueEnum::PointerValue(p) => Ok(p),
        other => anyhow::bail!("array data is not ptr: {other:?}"),
    }
}

/// Lower `a[i]` (bounds-checked load).
pub(crate) fn lower_load<'ctx>(
    gen: &mut Gen<'ctx>,
    cm: &ComputedMemberExpression<'_>,
) -> Result<FloatValue<'ctx>> {
    let base = expect_arr(gen.compile_expression(&cm.object)?, "index base")?;
    let idx_f = expect_num(gen.compile_expression(&cm.expression)?, "index")?;
    lower_load_by(gen, base, idx_f)
}

/// Bounds-checked load from a known base (shared with `?.`).
pub(crate) fn lower_load_by<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    idx_f: FloatValue<'ctx>,
) -> Result<FloatValue<'ctx>> {
    let idx_i = checked_index(gen, base, idx_f)?;
    let data = data_ptr(gen, base)?;
    let ep = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.f64_type(),
            data,
            &[idx_i],
            "arr.load",
        )
    }
    .map_err(|e| anyhow!("elem gep: {e:?}"))?;
    let v = gen
        .builder
        .build_load(gen.context.f64_type(), ep, "arr.val")
        .map_err(|e| anyhow!("elem load: {e:?}"))?;
    match v {
        inkwell::values::BasicValueEnum::FloatValue(f) => Ok(f),
        other => anyhow::bail!("array element is not f64: {other:?}"),
    }
}

/// Lower `a[i] = v` / `a[i] <op>= v` (checked store). Returns stored value.
pub(crate) fn lower_store<'ctx>(
    gen: &mut Gen<'ctx>,
    cm: &ComputedMemberExpression<'_>,
    op: AssignmentOperator,
    rhs: &oxc_ast::ast::Expression<'_>,
) -> Result<FloatValue<'ctx>> {
    let base = expect_arr(gen.compile_expression(&cm.object)?, "index base")?;
    let idx_f = expect_num(gen.compile_expression(&cm.expression)?, "index")?;
    let new_v = match op {
        AssignmentOperator::Assign => expect_num(gen.with_stack_hint(false, |g| g.compile_expression(rhs))?, "rhs")?,
        _ => {
            let cur = lower_load(gen, cm)?;
            let rhs_v = expect_num(gen.with_stack_hint(false, |g| g.compile_expression(rhs))?, "rhs")?;
            match op {
                AssignmentOperator::Addition => gen
                    .builder
                    .build_float_add(cur, rhs_v, "idxadd")
                    .map_err(|e| anyhow!("+=: {e:?}"))?,
                AssignmentOperator::Subtraction => gen
                    .builder
                    .build_float_sub(cur, rhs_v, "idxsub")
                    .map_err(|e| anyhow!("-=: {e:?}"))?,
                AssignmentOperator::Multiplication => gen
                    .builder
                    .build_float_mul(cur, rhs_v, "idxmul")
                    .map_err(|e| anyhow!("*=: {e:?}"))?,
                AssignmentOperator::Division => gen
                    .builder
                    .build_float_div(cur, rhs_v, "idxdiv")
                    .map_err(|e| anyhow!("/=: {e:?}"))?,
                AssignmentOperator::Remainder => gen
                    .builder
                    .build_float_rem(cur, rhs_v, "idxrem")
                    .map_err(|e| anyhow!("%=: {e:?}"))?,
                _ => anyhow::bail!("unsupported index assignment operator: {op:?}"),
            }
        }
    };
    // Re-check (index exprs could have side effects; keep one check site).
    let idx_i = checked_index(gen, base, idx_f)?;
    let data = data_ptr(gen, base)?;
    let ep = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.f64_type(),
            data,
            &[idx_i],
            "arr.store",
        )
    }
    .map_err(|e| anyhow!("elem gep: {e:?}"))?;
    gen.builder
        .build_store(ep, new_v)
        .map_err(|e| anyhow!("elem store: {e:?}"))?;
    Ok(new_v)
}

/// Lower `a.length` → double.
pub(crate) fn lower_length<'ctx>(
    gen: &mut Gen<'ctx>,
    obj: &oxc_ast::ast::Expression<'_>,
) -> Result<FloatValue<'ctx>> {
    let base = expect_arr(gen.compile_expression(obj)?, "length base")?;
    let st = struct_ty(gen);
    let len_p = gen
        .builder
        .build_struct_gep(st, base, 0, "len.p")
        .map_err(|e| anyhow!("len gep: {e:?}"))?;
    let len = gen
        .builder
        .build_load(gen.context.i64_type(), len_p, "len")
        .map_err(|e| anyhow!("len load: {e:?}"))?;
    let len = match len {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("array len is not i64: {other:?}"),
    };
    gen.builder
        .build_unsigned_int_to_float(len, gen.context.f64_type(), "len.f")
        .map_err(|e| anyhow!("len cvt: {e:?}"))
}

/// Print `[e0, e1]` (used by `console.*`). `last` selects trailing newline.
pub(crate) fn print_array<'ctx>(
    gen: &mut Gen<'ctx>,
    prefix: &str,
    base: PointerValue<'ctx>,
    last: bool,
) -> Result<()> {
    let printf = gen.printf_fn();
    let i64t = gen.context.i64_type();
    let f64t = gen.context.f64_type();

    let open = gen
        .builder
        .build_global_string_ptr(format!("{prefix}[").as_str(), "fmt.open")
        .map_err(|e| anyhow!("fmt: {e:?}"))?;
    gen.builder
        .build_call(printf, &[open.as_pointer_value().into()], "arr.open")
        .map_err(|e| anyhow!("printf: {e:?}"))?;

    let st = struct_ty(gen);
    let len_p = gen
        .builder
        .build_struct_gep(st, base, 0, "len.p")
        .map_err(|e| anyhow!("len gep: {e:?}"))?;
    let len_v = gen
        .builder
        .build_load(i64t, len_p, "len")
        .map_err(|e| anyhow!("len load: {e:?}"))?;
    let len_v = match len_v {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("array len is not i64: {other:?}"),
    };

    let parent = gen.current_fn()?;
    let pre = gen.builder.get_insert_block().expect("in block");
    let header = gen.context.append_basic_block(parent, "arr.header");
    let body = gen.context.append_basic_block(parent, "arr.body");
    let comma = gen.context.append_basic_block(parent, "arr.comma");
    let close = gen.context.append_basic_block(parent, "arr.close");
    let latch = gen.context.append_basic_block(parent, "arr.latch");
    let exit = gen.context.append_basic_block(parent, "arr.exit");

    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("arr loop: {e:?}"))?;
    gen.builder.position_at_end(header);
    let phi = gen
        .builder
        .build_phi(i64t, "arr.i")
        .map_err(|e| anyhow!("arr phi: {e:?}"))?;
    phi.add_incoming(&[(&i64t.const_zero(), pre)]);
    let i = match phi.as_basic_value() {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("arr counter is not i64: {other:?}"),
    };
    let more = gen
        .builder
        .build_int_compare(IntPredicate::ULT, i, len_v, "arr.more")
        .map_err(|e| anyhow!("arr cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(more, body, exit)
        .map_err(|e| anyhow!("arr br: {e:?}"))?;

    gen.builder.position_at_end(body);
    let data = data_ptr(gen, base)?;
    let ep = unsafe {
        gen.builder
            .build_in_bounds_gep(f64t, data, &[i], "arr.el")
    }
    .map_err(|e| anyhow!("elem gep: {e:?}"))?;
    let el = gen
        .builder
        .build_load(f64t, ep, "arr.val")
        .map_err(|e| anyhow!("elem load: {e:?}"))?;
    let fmt_num = gen
        .builder
        .build_global_string_ptr("%g", "fmt.el")
        .map_err(|e| anyhow!("fmt: {e:?}"))?;
    gen.builder
        .build_call(
            printf,
            &[fmt_num.as_pointer_value().into(), el.into()],
            "arr.el.print",
        )
        .map_err(|e| anyhow!("printf: {e:?}"))?;
    let next = gen
        .builder
        .build_int_add(i, i64t.const_int(1, false), "arr.next")
        .map_err(|e| anyhow!("arr inc: {e:?}"))?;
    let is_last = gen
        .builder
        .build_int_compare(IntPredicate::EQ, next, len_v, "arr.last")
        .map_err(|e| anyhow!("arr cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(is_last, close, comma)
        .map_err(|e| anyhow!("arr br: {e:?}"))?;

    gen.builder.position_at_end(comma);
    let fmt_comma = gen
        .builder
        .build_global_string_ptr(", ", "fmt.comma")
        .map_err(|e| anyhow!("fmt: {e:?}"))?;
    gen.builder
        .build_call(
            printf,
            &[fmt_comma.as_pointer_value().into()],
            "arr.comma.print",
        )
        .map_err(|e| anyhow!("printf: {e:?}"))?;
    gen.builder
        .build_unconditional_branch(latch)
        .map_err(|e| anyhow!("arr latch: {e:?}"))?;

    gen.builder.position_at_end(close);
    let tail = if last { "]\n" } else { "] " };
    let fmt_close = gen
        .builder
        .build_global_string_ptr(tail, "fmt.close")
        .map_err(|e| anyhow!("fmt: {e:?}"))?;
    gen.builder
        .build_call(
            printf,
            &[fmt_close.as_pointer_value().into()],
            "arr.close.print",
        )
        .map_err(|e| anyhow!("printf: {e:?}"))?;
    gen.builder
        .build_unconditional_branch(latch)
        .map_err(|e| anyhow!("arr latch: {e:?}"))?;

    gen.builder.position_at_end(latch);
    phi.add_incoming(&[(&next, latch)]);
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("arr back: {e:?}"))?;

    gen.builder.position_at_end(exit);
    // Empty array: loop never ran, close the bracket here.
    // (Non-empty arrays close in `close` and skip via loop exit… but both
    // paths converge here, so guard with len == 0.)
    let empty = gen
        .builder
        .build_int_compare(IntPredicate::EQ, len_v, i64t.const_zero(), "arr.empty")
        .map_err(|e| anyhow!("arr cmp: {e:?}"))?;
    let print_close = gen.context.append_basic_block(parent, "arr.empty.close");
    let done = gen.context.append_basic_block(parent, "arr.done");
    gen.builder
        .build_conditional_branch(empty, print_close, done)
        .map_err(|e| anyhow!("arr br: {e:?}"))?;
    gen.builder.position_at_end(print_close);
    gen.builder
        .build_call(
            printf,
            &[fmt_close.as_pointer_value().into()],
            "arr.empty.print",
        )
        .map_err(|e| anyhow!("printf: {e:?}"))?;
    gen.builder
        .build_unconditional_branch(done)
        .map_err(|e| anyhow!("arr done: {e:?}"))?;
    gen.builder.position_at_end(done);
    Ok(())
}

/// Truncate a double toward zero to `i64` (matches `ToIntegerOrInfinity`
/// for sane magnitudes; huge magnitudes are UB — documented).
/// Shared with string slicing (same index semantics).
pub(crate) fn to_index_pub<'ctx>(
    gen: &mut Gen<'ctx>,
    x: FloatValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    let i64t = gen.context.i64_type();
    let zero = gen.context.f64_type().const_float(0.0);
    let neg = gen
        .builder
        .build_float_compare(FloatPredicate::OLT, x, zero, "idx.neg")
        .map_err(|e| anyhow!("to_index: {e:?}"))?;
    let ax = gen
        .builder
        .build_float_neg(x, "idx.abs.neg")
        .map_err(|e| anyhow!("to_index: {e:?}"))?;
    let ax = gen
        .builder
        .build_select(neg, ax, x, "idx.abs")
        .map_err(|e| anyhow!("to_index: {e:?}"))?;
    let ax = match ax {
        inkwell::values::BasicValueEnum::FloatValue(v) => v,
        other => anyhow::bail!("abs is not f64: {other:?}"),
    };
    let ai = gen
        .builder
        .build_float_to_signed_int(ax, i64t, "idx.abs.i")
        .map_err(|e| anyhow!("to_index: {e:?}"))?;
    let back = gen
        .builder
        .build_int_neg(ai, "idx.neg.i")
        .map_err(|e| anyhow!("to_index: {e:?}"))?;
    let i = gen
        .builder
        .build_select(neg, back, ai, "idx.i")
        .map_err(|e| anyhow!("to_index: {e:?}"))?;
    match i {
        inkwell::values::BasicValueEnum::IntValue(v) => Ok(v),
        other => anyhow::bail!("index is not i64: {other:?}"),
    }
}

/// Clamp `v` into `[0, len]` (signed).
/// Shared with string slicing (same index semantics).
pub(crate) fn clamp_len_pub<'ctx>(
    gen: &mut Gen<'ctx>,
    v: IntValue<'ctx>,
    len: IntValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    let i64t = gen.context.i64_type();
    let lo = gen
        .builder
        .build_int_compare(IntPredicate::SLT, v, i64t.const_zero(), "clamp.lo")
        .map_err(|e| anyhow!("clamp: {e:?}"))?;
    let v = gen
        .builder
        .build_select(lo, i64t.const_zero(), v, "clamp.min")
        .map_err(|e| anyhow!("clamp: {e:?}"))?;
    let v = match v {
        inkwell::values::BasicValueEnum::IntValue(x) => x,
        other => anyhow::bail!("clamp is not i64: {other:?}"),
    };
    let hi = gen
        .builder
        .build_int_compare(IntPredicate::SGT, v, len, "clamp.hi")
        .map_err(|e| anyhow!("clamp: {e:?}"))?;
    let v = gen
        .builder
        .build_select(hi, len, v, "clamp.max")
        .map_err(|e| anyhow!("clamp: {e:?}"))?;
    match v {
        inkwell::values::BasicValueEnum::IntValue(x) => Ok(x),
        other => anyhow::bail!("clamp is not i64: {other:?}"),
    }
}

/// Linear scan with `==` (indexOf) or SameValueZero (includes).
/// Returns `(found, idx)` (`-1` when absent).
fn find_in<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    key: FloatValue<'ctx>,
    from: IntValue<'ctx>,
    same_nan: bool,
) -> Result<(IntValue<'ctx>, IntValue<'ctx>)> {
    let i64t = gen.context.i64_type();
    let len = len_value(gen, base)?;
    let data = data_ptr(gen, base)?;
    let start = clamp_len_pub(gen, from, len)?;
    let parent = gen.current_fn()?;
    let pre = gen.builder.get_insert_block().expect("in block");
    let header = gen.context.append_basic_block(parent, "scan.header");
    let body = gen.context.append_basic_block(parent, "scan.body");
    let hit = gen.context.append_basic_block(parent, "scan.hit");
    let next = gen.context.append_basic_block(parent, "scan.next");
    let miss = gen.context.append_basic_block(parent, "scan.miss");
    let done = gen.context.append_basic_block(parent, "scan.done");
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("scan loop: {e:?}"))?;
    gen.builder.position_at_end(header);
    let phi = gen
        .builder
        .build_phi(i64t, "scan.i")
        .map_err(|e| anyhow!("scan phi: {e:?}"))?;
    phi.add_incoming(&[(&start, pre)]);
    let i = match phi.as_basic_value() {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("scan counter is not i64: {other:?}"),
    };
    let more = gen
        .builder
        .build_int_compare(IntPredicate::ULT, i, len, "scan.more")
        .map_err(|e| anyhow!("scan cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(more, body, miss)
        .map_err(|e| anyhow!("scan br: {e:?}"))?;
    gen.builder.position_at_end(body);
    let el = load_unchecked(gen, data, i)?;
    let eq = gen
        .builder
        .build_float_compare(FloatPredicate::OEQ, el, key, "scan.eq")
        .map_err(|e| anyhow!("scan cmp: {e:?}"))?;
    let matched = if same_nan {
        let nan_el = gen
            .builder
            .build_float_compare(FloatPredicate::UNO, el, el, "scan.nan.a")
            .map_err(|e| anyhow!("scan cmp: {e:?}"))?;
        let nan_key = gen
            .builder
            .build_float_compare(FloatPredicate::UNO, key, key, "scan.nan.b")
            .map_err(|e| anyhow!("scan cmp: {e:?}"))?;
        let both = gen
            .builder
            .build_and(nan_el, nan_key, "scan.both")
            .map_err(|e| anyhow!("scan and: {e:?}"))?;
        gen.builder
            .build_or(eq, both, "scan.match")
            .map_err(|e| anyhow!("scan or: {e:?}"))?
    } else {
        eq
    };
    gen.builder
        .build_conditional_branch(matched, hit, next)
        .map_err(|e| anyhow!("scan br: {e:?}"))?;
    gen.builder.position_at_end(hit);
    gen.builder
        .build_unconditional_branch(done)
        .map_err(|e| anyhow!("scan done: {e:?}"))?;
    gen.builder.position_at_end(next);
    let inc = gen
        .builder
        .build_int_add(i, i64t.const_int(1, false), "scan.inc")
        .map_err(|e| anyhow!("scan inc: {e:?}"))?;
    phi.add_incoming(&[(&inc, next)]);
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("scan back: {e:?}"))?;
    gen.builder.position_at_end(miss);
    gen.builder
        .build_unconditional_branch(done)
        .map_err(|e| anyhow!("scan done: {e:?}"))?;
    gen.builder.position_at_end(done);
    let idx = gen
        .builder
        .build_phi(i64t, "scan.idx")
        .map_err(|e| anyhow!("scan phi: {e:?}"))?;
    idx.add_incoming(&[(&i, hit), (&i64t.const_int(!0, true), miss)]);
    let found = gen
        .builder
        .build_phi(gen.context.bool_type(), "scan.found")
        .map_err(|e| anyhow!("scan phi: {e:?}"))?;
    found.add_incoming(&[
        (
            &gen.context.bool_type().const_int(1, false),
            hit,
        ),
        (
            &gen.context.bool_type().const_int(0, false),
            miss,
        ),
    ]);
    let idx = match idx.as_basic_value() {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("scan idx is not i64: {other:?}"),
    };
    let found = match found.as_basic_value() {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("scan flag is not i1: {other:?}"),
    };
    Ok((found, idx))
}

fn num_arg<'ctx>(
    gen: &mut Gen<'ctx>,
    args: &[oxc_ast::ast::Argument<'_>],
    i: usize,
    what: &str,
) -> Result<FloatValue<'ctx>> {
    let a = args
        .get(i)
        .ok_or_else(|| anyhow!("{what} expects more arguments"))?;
    let e = super::argument_to_expression(a)?;
    super::expect_num(gen.compile_expression(e)?, what)
}

/// Copy `n` doubles `src` → `dst` (shared grow primitive).
pub(crate) fn copy_all<'ctx>(
    gen: &mut Gen<'ctx>,
    src: PointerValue<'ctx>,
    dst: PointerValue<'ctx>,
    n: IntValue<'ctx>,
) -> Result<()> {
    let i64t = gen.context.i64_type();
    let parent = gen.current_fn()?;
    let pre = gen.builder.get_insert_block().expect("in block");
    let header = gen.context.append_basic_block(parent, "cc.all.h");
    let body = gen.context.append_basic_block(parent, "cc.all.b");
    let exit = gen.context.append_basic_block(parent, "cc.all.e");
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("copy loop: {e:?}"))?;
    gen.builder.position_at_end(header);
    let phi = gen
        .builder
        .build_phi(i64t, "cc.all.i")
        .map_err(|e| anyhow!("copy phi: {e:?}"))?;
    phi.add_incoming(&[(&i64t.const_zero(), pre)]);
    let j = match phi.as_basic_value() {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("copy counter is not i64: {other:?}"),
    };
    let more = gen
        .builder
        .build_int_compare(IntPredicate::ULT, j, n, "cc.all.more")
        .map_err(|e| anyhow!("copy cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(more, body, exit)
        .map_err(|e| anyhow!("copy br: {e:?}"))?;
    gen.builder.position_at_end(body);
    let el = load_unchecked(gen, src, j)?;
    store_unchecked(gen, dst, j, el)?;
    let next = gen
        .builder
        .build_int_add(j, i64t.const_int(1, false), "cc.all.next")
        .map_err(|e| anyhow!("copy inc: {e:?}"))?;
    phi.add_incoming(&[(&next, body)]);
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("copy back: {e:?}"))?;
    gen.builder.position_at_end(exit);
    Ok(())
}

/// `a.length = n`: truncate, or extend zero-filled.
pub(crate) fn set_length<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    n: FloatValue<'ctx>,
) -> Result<FloatValue<'ctx>> {
    let i64t = gen.context.i64_type();
    let new_len = to_index_pub(gen, n)?;
    // Negative lengths are RangeErrors in JS — trap loudly.
    let neg = gen
        .builder
        .build_int_compare(IntPredicate::SLT, new_len, i64t.const_zero(), "len.neg")
        .map_err(|e| anyhow!("length: {e:?}"))?;
    let ok = gen
        .builder
        .build_not(neg, "len.ok")
        .map_err(|e| anyhow!("length: {e:?}"))?;
    super::heap::trap_unless(gen, ok, "negative array length")?;
    let old_len = len_value(gen, base)?;
    let shrink = gen
        .builder
        .build_int_compare(IntPredicate::ULE, new_len, old_len, "len.shrink")
        .map_err(|e| anyhow!("length: {e:?}"))?;
    let parent = gen.current_fn()?;
    let trunc_bb = gen.context.append_basic_block(parent, "len.trunc");
    let grow_bb = gen.context.append_basic_block(parent, "len.grow");
    let done_bb = gen.context.append_basic_block(parent, "len.done");
    gen.builder
        .build_conditional_branch(shrink, trunc_bb, grow_bb)
        .map_err(|e| anyhow!("length br: {e:?}"))?;
    gen.builder.position_at_end(trunc_bb);
    set_len(gen, base, new_len)?;
    gen.builder
        .build_unconditional_branch(done_bb)
        .map_err(|e| anyhow!("length done: {e:?}"))?;
    gen.builder.position_at_end(grow_bb);
    // Grow: realloc + zero-fill the extension.
    let eight = i64t.const_int(8, false);
    let bytes = gen
        .builder
        .build_int_mul(new_len, eight, "len.bytes")
        .map_err(|e| anyhow!("length: {e:?}"))?;
    let total = gen
        .builder
        .build_int_add(bytes, eight, "len.total")
        .map_err(|e| anyhow!("length: {e:?}"))?;
    let new_data = super::heap::ts_alloc(gen, total, "len.data")?;
    let old_data = data_ptr(gen, base)?;
    copy_all(gen, old_data, new_data, old_len)?;
    let zero = gen.context.f64_type().const_float(0.0);
    // Fill [old_len, new_len) with +0.
    let fill_parent = gen.current_fn()?;
    let fill_pre = gen.builder.get_insert_block().expect("in block");
    let fh = gen.context.append_basic_block(fill_parent, "len.fill.h");
    let fb = gen.context.append_basic_block(fill_parent, "len.fill.b");
    let fe = gen.context.append_basic_block(fill_parent, "len.fill.e");
    gen.builder
        .build_unconditional_branch(fh)
        .map_err(|e| anyhow!("fill loop: {e:?}"))?;
    gen.builder.position_at_end(fh);
    let fphi = gen
        .builder
        .build_phi(i64t, "len.fill.i")
        .map_err(|e| anyhow!("fill phi: {e:?}"))?;
    fphi.add_incoming(&[(&old_len, fill_pre)]);
    let fi = match fphi.as_basic_value() {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("fill counter is not i64: {other:?}"),
    };
    let fmore = gen
        .builder
        .build_int_compare(IntPredicate::ULT, fi, new_len, "len.fill.more")
        .map_err(|e| anyhow!("fill cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(fmore, fb, fe)
        .map_err(|e| anyhow!("fill br: {e:?}"))?;
    gen.builder.position_at_end(fb);
    store_unchecked(gen, new_data, fi, zero)?;
    let fnext = gen
        .builder
        .build_int_add(fi, i64t.const_int(1, false), "len.fill.next")
        .map_err(|e| anyhow!("fill inc: {e:?}"))?;
    fphi.add_incoming(&[(&fnext, fb)]);
    gen.builder
        .build_unconditional_branch(fh)
        .map_err(|e| anyhow!("fill back: {e:?}"))?;
    gen.builder.position_at_end(fe);
    let st = struct_ty(gen);
    let data_p = gen
        .builder
        .build_struct_gep(st, base, 1, "len.data.p")
        .map_err(|e| anyhow!("data gep: {e:?}"))?;
    gen.builder
        .build_store(data_p, new_data)
        .map_err(|e| anyhow!("data store: {e:?}"))?;
    set_len(gen, base, new_len)?;
    gen.builder
        .build_unconditional_branch(done_bb)
        .map_err(|e| anyhow!("length done: {e:?}"))?;
    gen.builder.position_at_end(done_bb);
    gen.builder
        .build_unsigned_int_to_float(new_len, gen.context.f64_type(), "len.f")
        .map_err(|e| anyhow!("length: {e:?}"))
}

/// Array methods: push/pop/slice/concat/indexOf/includes/reverse/sort.
/// `sort`/`reverse` mutate in place and return 0.0 (the array reference
/// can't cross the f64 ABI — documented divergence).
pub(crate) fn lower_array_method<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    method: &str,
    args: &[oxc_ast::ast::Argument<'_>],
) -> Result<Val<'ctx>> {
    let f64t = gen.context.f64_type();
    let i64t = gen.context.i64_type();
    let zero_f = f64t.const_float(0.0);
    match method {
        "map" | "filter" | "forEach" | "find" | "findIndex" | "some" | "every" => {
            return lower_hof(gen, base, method, args);
        }
        "push" => {
            for (k, a) in args.iter().enumerate() {
                let e = super::argument_to_expression(a)?;
                let v = super::expect_num(
                    gen.compile_expression(e)?,
                    &format!("push arg {k}"),
                )?;
                super::collections::push_back(gen, base, v)?;
            }
            let n = len_value(gen, base)?;
            Ok(Val::Num(gen.builder.build_unsigned_int_to_float(
                n, f64t, "push.n",
            ).map_err(|e| anyhow!("push: {e:?}"))?))
        }
        "pop" => {
            if !args.is_empty() {
                anyhow::bail!("pop() takes no arguments");
            }
            let len = len_value(gen, base)?;
            let empty = gen
                .builder
                .build_int_compare(IntPredicate::EQ, len, i64t.const_zero(), "pop.empty")
                .map_err(|e| anyhow!("pop: {e:?}"))?;
            let parent = gen.current_fn()?;
            let some_bb = gen.context.append_basic_block(parent, "pop.some");
            let none_bb = gen.context.append_basic_block(parent, "pop.none");
            let merge_bb = gen.context.append_basic_block(parent, "pop.merge");
            gen.builder
                .build_conditional_branch(empty, none_bb, some_bb)
                .map_err(|e| anyhow!("pop br: {e:?}"))?;
            gen.builder.position_at_end(none_bb);
            gen.builder
                .build_unconditional_branch(merge_bb)
                .map_err(|e| anyhow!("pop merge: {e:?}"))?;
            let none_end = gen.builder.get_insert_block().expect("none end");
            gen.builder.position_at_end(some_bb);
            let one = i64t.const_int(1, false);
            let last = gen
                .builder
                .build_int_sub(len, one, "pop.last")
                .map_err(|e| anyhow!("pop: {e:?}"))?;
            let data = data_ptr(gen, base)?;
            let v = load_unchecked(gen, data, last)?;
            set_len(gen, base, last)?;
            gen.builder
                .build_unconditional_branch(merge_bb)
                .map_err(|e| anyhow!("pop merge: {e:?}"))?;
            let some_end = gen.builder.get_insert_block().expect("some end");
            gen.builder.position_at_end(merge_bb);
            let phi = gen
                .builder
                .build_phi(f64t, "pop.phi")
                .map_err(|e| anyhow!("pop phi: {e:?}"))?;
            phi.add_incoming(&[(&zero_f, none_end), (&v, some_end)]);
            match phi.as_basic_value() {
                inkwell::values::BasicValueEnum::FloatValue(f) => Ok(Val::Num(f)),
                other => anyhow::bail!("pop phi not f64: {other:?}"),
            }
        }
        "slice" => {
            if args.len() > 2 {
                anyhow::bail!("slice() takes 0–2 arguments");
            }
            let len = len_value(gen, base)?;
            let s = if args.is_empty() {
                i64t.const_zero()
            } else {
                let x = num_arg(gen, args, 0, "slice")?;
                let t = to_index_pub(gen, x)?;
                let a = adjust_index_pub(gen, t, len)?;
                clamp_len_pub(gen, a, len)?
            };
            let e = if args.len() < 2 {
                len
            } else {
                let x = num_arg(gen, args, 1, "slice")?;
                let t = to_index_pub(gen, x)?;
                let a = adjust_index_pub(gen, t, len)?;
                clamp_len_pub(gen, a, len)?
            };
            // count = max(e - s, 0).
            let diff = gen
                .builder
                .build_int_sub(e, s, "slice.diff")
                .map_err(|e| anyhow!("slice: {e:?}"))?;
            let neg = gen
                .builder
                .build_int_compare(IntPredicate::SLT, diff, i64t.const_zero(), "slice.neg")
                .map_err(|e| anyhow!("slice: {e:?}"))?;
            let count = gen
                .builder
                .build_select(neg, i64t.const_zero(), diff, "slice.count")
                .map_err(|e| anyhow!("slice: {e:?}"))?;
            let count = match count {
                inkwell::values::BasicValueEnum::IntValue(v) => v,
                other => anyhow::bail!("slice count is not i64: {other:?}"),
            };
            let (dst, dst_data) = alloc_array(gen, count)?;
            let src_data = data_ptr(gen, base)?;
            // Copy src[s + j] → dst[j].
            let parent = gen.current_fn()?;
            let pre = gen.builder.get_insert_block().expect("in block");
            let header = gen.context.append_basic_block(parent, "slice.header");
            let body = gen.context.append_basic_block(parent, "slice.body");
            let exit = gen.context.append_basic_block(parent, "slice.exit");
            gen.builder
                .build_unconditional_branch(header)
                .map_err(|e| anyhow!("slice loop: {e:?}"))?;
            gen.builder.position_at_end(header);
            let phi = gen
                .builder
                .build_phi(i64t, "slice.i")
                .map_err(|e| anyhow!("slice phi: {e:?}"))?;
            phi.add_incoming(&[(&i64t.const_zero(), pre)]);
            let j = match phi.as_basic_value() {
                inkwell::values::BasicValueEnum::IntValue(v) => v,
                other => anyhow::bail!("slice counter is not i64: {other:?}"),
            };
            let more = gen
                .builder
                .build_int_compare(IntPredicate::ULT, j, count, "slice.more")
                .map_err(|e| anyhow!("slice cmp: {e:?}"))?;
            gen.builder
                .build_conditional_branch(more, body, exit)
                .map_err(|e| anyhow!("slice br: {e:?}"))?;
            gen.builder.position_at_end(body);
            let at = gen
                .builder
                .build_int_add(s, j, "slice.at")
                .map_err(|e| anyhow!("slice: {e:?}"))?;
            let el = load_unchecked(gen, src_data, at)?;
            store_unchecked(gen, dst_data, j, el)?;
            let next = gen
                .builder
                .build_int_add(j, i64t.const_int(1, false), "slice.next")
                .map_err(|e| anyhow!("slice inc: {e:?}"))?;
            phi.add_incoming(&[(&next, body)]);
            gen.builder
                .build_unconditional_branch(header)
                .map_err(|e| anyhow!("slice back: {e:?}"))?;
            gen.builder.position_at_end(exit);
            Ok(Val::Arr(dst))
        }
        "concat" => {
            // Total = self + Σ (array lens, 1 per number).
            let mut total = len_value(gen, base)?;
            enum Part<'a> {
                Arr(PointerValue<'a>),
                Num(FloatValue<'a>),
            }
            let mut parts: Vec<Part<'ctx>> = Vec::new();
            for (k, a) in args.iter().enumerate() {
                let e = super::argument_to_expression(a)?;
                match gen.compile_expression(e)? {
                    Val::Arr(p) => {
                        let l = len_value(gen, p)?;
                        total = gen
                            .builder
                            .build_int_add(total, l, "concat.total")
                            .map_err(|e| anyhow!("concat: {e:?}"))?;
                        parts.push(Part::Arr(p));
                    }
                    Val::Func(_) => anyhow::bail!("cannot concat a function"),
                    Val::Num(f) => {
                        total = gen
                            .builder
                            .build_int_add(total, i64t.const_int(1, false), "concat.total")
                            .map_err(|e| anyhow!("concat: {e:?}"))?;
                        let _ = k;
                        parts.push(Part::Num(f));
                    }
                    Val::Obj { .. } => {
                        anyhow::bail!("concat() takes numbers and number[] in V0")
                    }
                    Val::Str(_) => {
                        anyhow::bail!("concat() takes numbers and number[] in V0 (strings need StrArray)")
                    }
                }
            }
            let (dst, dst_data) = alloc_array(gen, total)?;
            let off_ptr = gen.alloca_i64_entry("concat.off")?;
            gen.builder
                .build_store(off_ptr, i64t.const_zero())
                .map_err(|e| anyhow!("concat store: {e:?}"))?;
            // Self first.
            let self_len = len_value(gen, base)?;
            let self_data = data_ptr(gen, base)?;
            copy_range_into(gen, self_data, i64t.const_zero(), self_len, dst_data, off_ptr)?;
            for part in parts.iter() {
                match part {
                    Part::Arr(p) => {
                        let l = len_value(gen, *p)?;
                        let d = data_ptr(gen, *p)?;
                        copy_range_into(gen, d, i64t.const_zero(), l, dst_data, off_ptr)?;
                    }
                    Part::Num(f) => {
                        let off = load_off(gen, off_ptr)?;
                        store_unchecked(gen, dst_data, off, *f)?;
                        bump_off(gen, off_ptr)?;
                    }
                }
            }
            Ok(Val::Arr(dst))
        }
        "indexOf" => {
            let key = num_arg(gen, args, 0, "indexOf")?;
            let from = if args.len() > 1 {
                let farg = num_arg(gen, args, 1, "indexOf")?;
                to_index_pub(gen, farg)?
            } else {
                i64t.const_zero()
            };
            let (_, idx) = find_in(gen, base, key, from, false)?;
            Ok(Val::Num(gen.builder.build_signed_int_to_float(
                idx, f64t, "indexof.f",
            ).map_err(|e| anyhow!("indexOf: {e:?}"))?))
        }
        "includes" => {
            let key = num_arg(gen, args, 0, "includes")?;
            let from = if args.len() > 1 {
                let farg = num_arg(gen, args, 1, "includes")?;
                to_index_pub(gen, farg)?
            } else {
                i64t.const_zero()
            };
            let (found, _) = find_in(gen, base, key, from, true)?;
            Ok(Val::Num(gen.builder.build_unsigned_int_to_float(
                found, f64t, "includes.f",
            ).map_err(|e| anyhow!("includes: {e:?}"))?))
        }
        "reverse" => {
            // In-place two-pointer reversal; returns 0.0 (reference
            // can't cross the f64 ABI — documented divergence).
            let len = len_value(gen, base)?;
            let data = data_ptr(gen, base)?;
            let parent = gen.current_fn()?;
            let pre = gen.builder.get_insert_block().expect("in block");
            let header = gen.context.append_basic_block(parent, "rev.header");
            let body = gen.context.append_basic_block(parent, "rev.body");
            let exit = gen.context.append_basic_block(parent, "rev.exit");
            let half = gen
                .builder
                .build_int_unsigned_div(len, i64t.const_int(2, false), "rev.half")
                .map_err(|e| anyhow!("reverse: {e:?}"))?;
            gen.builder
                .build_unconditional_branch(header)
                .map_err(|e| anyhow!("reverse loop: {e:?}"))?;
            gen.builder.position_at_end(header);
            let phi = gen
                .builder
                .build_phi(i64t, "rev.i")
                .map_err(|e| anyhow!("reverse phi: {e:?}"))?;
            phi.add_incoming(&[(&i64t.const_zero(), pre)]);
            let j = match phi.as_basic_value() {
                inkwell::values::BasicValueEnum::IntValue(v) => v,
                other => anyhow::bail!("reverse counter is not i64: {other:?}"),
            };
            let more = gen
                .builder
                .build_int_compare(IntPredicate::ULT, j, half, "rev.more")
                .map_err(|e| anyhow!("reverse cmp: {e:?}"))?;
            gen.builder
                .build_conditional_branch(more, body, exit)
                .map_err(|e| anyhow!("reverse br: {e:?}"))?;
            gen.builder.position_at_end(body);
            let one = i64t.const_int(1, false);
            let k = gen
                .builder
                .build_int_sub(gen.builder.build_int_sub(len, j, "rev.k0").map_err(|e| anyhow!("reverse: {e:?}"))?, one, "rev.k")
                .map_err(|e| anyhow!("reverse: {e:?}"))?;
            let a = load_unchecked(gen, data, j)?;
            let b = load_unchecked(gen, data, k)?;
            store_unchecked(gen, data, j, b)?;
            store_unchecked(gen, data, k, a)?;
            let next = gen
                .builder
                .build_int_add(j, one, "rev.next")
                .map_err(|e| anyhow!("reverse inc: {e:?}"))?;
            phi.add_incoming(&[(&next, body)]);
            gen.builder
                .build_unconditional_branch(header)
                .map_err(|e| anyhow!("reverse back: {e:?}"))?;
            gen.builder.position_at_end(exit);
            Ok(Val::Num(zero_f))
        }
        "sort" => {
            // In-place insertion sort (numeric ascending); returns 0.0
            // (reference can't cross the f64 ABI — documented).
            if !args.is_empty() {
                anyhow::bail!("sort() takes no comparator in V0 (numeric ascending only)");
            }
            let len = len_value(gen, base)?;
            let data = data_ptr(gen, base)?;
            let parent = gen.current_fn()?;
            let pre = gen.builder.get_insert_block().expect("in block");
            let outer_h = gen.context.append_basic_block(parent, "sort.outer.h");
            let outer_b = gen.context.append_basic_block(parent, "sort.outer.b");
            let outer_e = gen.context.append_basic_block(parent, "sort.outer.e");
            gen.builder
                .build_unconditional_branch(outer_h)
                .map_err(|e| anyhow!("sort loop: {e:?}"))?;
            gen.builder.position_at_end(outer_h);
            let ophi = gen
                .builder
                .build_phi(i64t, "sort.i")
                .map_err(|e| anyhow!("sort phi: {e:?}"))?;
            ophi.add_incoming(&[(&i64t.const_int(1, false), pre)]);
            let oi = match ophi.as_basic_value() {
                inkwell::values::BasicValueEnum::IntValue(v) => v,
                other => anyhow::bail!("sort counter is not i64: {other:?}"),
            };
            let omore = gen
                .builder
                .build_int_compare(IntPredicate::ULT, oi, len, "sort.more")
                .map_err(|e| anyhow!("sort cmp: {e:?}"))?;
            gen.builder
                .build_conditional_branch(omore, outer_b, outer_e)
                .map_err(|e| anyhow!("sort br: {e:?}"))?;
            gen.builder.position_at_end(outer_b);
            let key = load_unchecked(gen, data, oi)?;
            // Shift while a[j] > key (signed j via i64 underflow guard).
            let inner_h = gen.context.append_basic_block(parent, "sort.inner.h");
            let inner_b = gen.context.append_basic_block(parent, "sort.inner.b");
            let noshift = gen.context.append_basic_block(parent, "sort.noshift");
            let jm1 = gen
                .builder
                .build_int_sub(oi, i64t.const_int(1, false), "sort.j.init")
                .map_err(|e| anyhow!("sort: {e:?}"))?;
            // j lives in an alloca (mutated across inner iterations).
            let j_ptr = gen.alloca_entry("sort.j")?;
            gen.builder
                .build_store(j_ptr, jm1)
                .map_err(|e| anyhow!("sort store: {e:?}"))?;
            gen.builder
                .build_unconditional_branch(inner_h)
                .map_err(|e| anyhow!("sort inner: {e:?}"))?;
            gen.builder.position_at_end(inner_h);
            let jv = gen
                .builder
                .build_load(i64t, j_ptr, "sort.j")
                .map_err(|e| anyhow!("sort load: {e:?}"))?;
            let jv = match jv {
                inkwell::values::BasicValueEnum::IntValue(v) => v,
                other => anyhow::bail!("sort j is not i64: {other:?}"),
            };
            let ge0 = gen
                .builder
                .build_int_compare(
                    IntPredicate::SGE,
                    jv,
                    i64t.const_zero(),
                    "sort.ge0",
                )
                .map_err(|e| anyhow!("sort cmp: {e:?}"))?;
            // Peek a[j] only when j >= 0 (guard evaluates lazily via blocks).
            let peek = gen.context.append_basic_block(parent, "sort.peek");
            gen.builder
                .build_conditional_branch(ge0, peek, noshift)
                .map_err(|e| anyhow!("sort br: {e:?}"))?;
            gen.builder.position_at_end(peek);
            let aj = load_unchecked(gen, data, jv)?;
            let gt = gen
                .builder
                .build_float_compare(FloatPredicate::OGT, aj, key, "sort.gt")
                .map_err(|e| anyhow!("sort cmp: {e:?}"))?;
            gen.builder
                .build_conditional_branch(gt, inner_b, noshift)
                .map_err(|e| anyhow!("sort br: {e:?}"))?;
            gen.builder.position_at_end(inner_b);
            let jp1 = gen
                .builder
                .build_int_add(jv, i64t.const_int(1, false), "sort.jp1")
                .map_err(|e| anyhow!("sort: {e:?}"))?;
            store_unchecked(gen, data, jp1, aj)?;
            let jdec = gen
                .builder
                .build_int_sub(jv, i64t.const_int(1, false), "sort.jdec")
                .map_err(|e| anyhow!("sort: {e:?}"))?;
            gen.builder
                .build_store(j_ptr, jdec)
                .map_err(|e| anyhow!("sort store: {e:?}"))?;
            gen.builder
                .build_unconditional_branch(inner_h)
                .map_err(|e| anyhow!("sort back: {e:?}"))?;
            gen.builder.position_at_end(noshift);
            // Write key at j+1 (j reloaded: may have shifted).
            let jv2 = gen
                .builder
                .build_load(i64t, j_ptr, "sort.j2")
                .map_err(|e| anyhow!("sort load: {e:?}"))?;
            let jv2 = match jv2 {
                inkwell::values::BasicValueEnum::IntValue(v) => v,
                other => anyhow::bail!("sort j is not i64: {other:?}"),
            };
            let at = gen
                .builder
                .build_int_add(jv2, i64t.const_int(1, false), "sort.at")
                .map_err(|e| anyhow!("sort: {e:?}"))?;
            store_unchecked(gen, data, at, key)?;
            let onext = gen
                .builder
                .build_int_add(oi, i64t.const_int(1, false), "sort.next")
                .map_err(|e| anyhow!("sort inc: {e:?}"))?;
            ophi.add_incoming(&[(&onext, noshift)]);
            gen.builder
                .build_unconditional_branch(outer_h)
                .map_err(|e| anyhow!("sort back: {e:?}"))?;
            gen.builder.position_at_end(outer_e);
            // `noshift` needs a terminator on all paths — it falls to the
            // key-write above, which always terminates via outer backedge.
            Ok(Val::Num(zero_f))
        }
        _ => anyhow::bail!(
            "unknown array method `{method}` (push/pop/slice/concat/indexOf/includes/reverse/sort/map/filter/forEach/find/findIndex/some/every, .length)"
        ),
    }
}

/// Higher-order methods over closures (`map/filter/forEach/find/…`).
/// The callback (arrow, function expression, named function, or closure
/// binding — possibly capturing) runs per element as `cb(value[, index])`;
/// callbacks take numbers and return numbers (predicate truthiness is
/// `!= 0.0`, like the rest of the numeric core).
fn lower_hof<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    method: &str,
    args: &[oxc_ast::ast::Argument<'_>],
) -> Result<Val<'ctx>> {
    use oxc_ast::ast::Expression as E;
    if args.len() != 1 {
        anyhow::bail!("{method}() takes exactly 1 callback");
    }
    let e = super::argument_to_expression(&args[0])?;
    // Lower the callback to a closure value (arrows capture here).
    let closure = match e {
        E::ArrowFunctionExpression(a) => match gen.lower_arrow(a)? {
            Val::Func(p) => p,
            _ => unreachable!("arrows yield closures"),
        },
        E::FunctionExpression(f) => match gen.lower_funexpr(f)? {
            Val::Func(p) => p,
            _ => unreachable!("funexprs yield closures"),
        },
        E::Identifier(id) => {
            let name = id.name.as_str();
            // Boxes, locals, then bare references (mirrors lookup).
            if let Some(b) = gen.boxes.get(name).copied() {
                match gen.load_boxed(name, b)? {
                    Val::Func(p) => p,
                    _ => anyhow::bail!("{method}() callback `{name}` is not a function"),
                }
            } else if let Some(slot) = gen.vars.get(name).copied() {
                match gen.load_var(name, slot)? {
                    Val::Func(p) => p,
                    _ => anyhow::bail!("{method}() callback `{name}` is not a function"),
                }
            } else if let Some(qual) = gen.resolve_fn(name) {
                let id = *gen.func_ids.get(&qual).ok_or_else(|| {
                    anyhow!("callback `{name}` was not pre-declared (compiler bug)")
                })?;
                let env = gen.closure_env_for(&qual)?;
                gen.make_closure(id, env)?
            } else {
                anyhow::bail!("{method}() callback `{name}` is not defined");
            }
        }
        _ => anyhow::bail!("{method}() needs a function (arrow, named, or binding)"),
    };
    let i64t = gen.context.i64_type();
    let f64t = gen.context.f64_type();
    let len = len_value(gen, base)?;
    let data = data_ptr(gen, base)?;
    let parent = gen.current_fn()?;
    // Result array for map/filter (forEach/find/some/every don't need one,
    // but filter grows via push_back — allocate lazily per method below).
    let (out_base, out_data) = if method == "map" {
        let (b, d) = alloc_array(gen, len)?;
        (Some(b), Some(d))
    } else if method == "filter" {
        let (b, _) = alloc_array(gen, i64t.const_zero())?;
        (Some(b), None)
    } else {
        (None, None)
    };
    // Indexed loop with live length (spec: visits appended items).
    let idx_ptr = gen.alloca_i64_entry("hof.idx")?;
    gen.builder
        .build_store(idx_ptr, i64t.const_zero())
        .map_err(|e| anyhow!("hof store: {e:?}"))?;
    let header = gen.context.append_basic_block(parent, "hof.cond");
    let body_bb = gen.context.append_basic_block(parent, "hof.body");
    let latch = gen.context.append_basic_block(parent, "hof.latch");
    let end = gen.context.append_basic_block(parent, "hof.end");
    // Early-exit methods need a result slot + exit edge.
    let needs_result = matches!(method, "find" | "findIndex" | "some" | "every");
    let res_ptr = if needs_result {
        let p = gen.alloca_entry("hof.res")?;
        let init = match method {
            "find" => f64t.const_float(0.0),
            "findIndex" => f64t.const_float(-1.0),
            "some" => f64t.const_float(0.0),
            _ => f64t.const_float(1.0),
        };
        gen.builder
            .build_store(p, init)
            .map_err(|e| anyhow!("hof store: {e:?}"))?;
        Some(p)
    } else {
        None
    };
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("hof entry: {e:?}"))?;
    gen.builder.position_at_end(header);
    let i = gen
        .builder
        .build_load(i64t, idx_ptr, "hof.i")
        .map_err(|e| anyhow!("hof load: {e:?}"))?;
    let i = match i {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("hof counter is not i64: {other:?}"),
    };
    let cur_len = len_value(gen, base)?;
    let more = gen
        .builder
        .build_int_compare(inkwell::IntPredicate::ULT, i, cur_len, "hof.more")
        .map_err(|e| anyhow!("hof cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(more, body_bb, end)
        .map_err(|e| anyhow!("hof branch: {e:?}"))?;
    gen.builder.position_at_end(body_bb);
    let el = load_unchecked(gen, data, i)?;
    // Callback invocation `cb(el[, i])`: callbacks taking 1–2 numbers.
    // The closure value is loop-invariant (hoisted by LLVM) — only the
    // switch dispatch repeats per element (jump-table, predictable).
    let r = gen.indirect_call_value(closure, vec![Val::Num(el)], method)?;
    let rv = match r {
        Val::Num(f) => f,
        _ => anyhow::bail!("{method}() callback must return a number"),
    };
    // Throwing callbacks unwind the loop immediately (the flag persists;
    // the end check below propagates out of the enclosing function).
    {
        let set = gen.throw_flag_set()?;
        let parent = gen.current_fn()?;
        let cont_bb = gen.context.append_basic_block(parent, "hof.cont");
        gen.builder
            .build_conditional_branch(set, end, cont_bb)
            .map_err(|e| anyhow!("hof br: {e:?}"))?;
        gen.builder.position_at_end(cont_bb);
    }
    match method {
        "map" => {
            let od = out_data.expect("map out");
            // Index within bounds by construction (same length).
            store_unchecked(gen, od, i, rv)?;
        }
        "filter" => {
            // Predicate truthy → push element (not the predicate value).
            let keep = gen
                .builder
                .build_float_compare(
                    inkwell::FloatPredicate::ONE,
                    rv,
                    f64t.const_float(0.0),
                    "hof.keep",
                )
                .map_err(|e| anyhow!("filter: {e:?}"))?;
            let push_bb = gen.context.append_basic_block(parent, "hof.push");
            let skip_bb = gen.context.append_basic_block(parent, "hof.skip");
            gen.builder
                .build_conditional_branch(keep, push_bb, skip_bb)
                .map_err(|e| anyhow!("filter br: {e:?}"))?;
            gen.builder.position_at_end(push_bb);
            super::collections::push_back(gen, out_base.expect("filter out"), el)?;
            gen.builder
                .build_unconditional_branch(skip_bb)
                .map_err(|e| anyhow!("filter merge: {e:?}"))?;
            gen.builder.position_at_end(skip_bb);
        }
        "forEach" => {}
        "find" | "findIndex" | "some" | "every" => {
            let rp = res_ptr.expect("hof result");
            let hit = gen
                .builder
                .build_float_compare(
                    inkwell::FloatPredicate::ONE,
                    rv,
                    f64t.const_float(0.0),
                    "hof.hit",
                )
                .map_err(|e| anyhow!("hof test: {e:?}"))?;
            // `every` inverts (exit on first falsy); others exit on truthy.
            let (take, skip) = if method == "every" {
                let not = gen
                    .builder
                    .build_not(hit, "hof.not")
                    .map_err(|e| anyhow!("every: {e:?}"))?;
                (not, hit)
            } else {
                (hit, {
                    let n = gen
                        .builder
                        .build_not(hit, "hof.nothit")
                        .map_err(|e| anyhow!("hof: {e:?}"))?;
                    n
                })
            };
            let _ = skip;
            let take_bb = gen.context.append_basic_block(parent, "hof.take");
            let cont_bb = gen.context.append_basic_block(parent, "hof.cont");
            gen.builder
                .build_conditional_branch(take, take_bb, cont_bb)
                .map_err(|e| anyhow!("hof br: {e:?}"))?;
            gen.builder.position_at_end(take_bb);
            let val = match method {
                "find" => el,
                "findIndex" => gen
                    .builder
                    .build_unsigned_int_to_float(i, f64t, "hof.idx.f")
                    .map_err(|e| anyhow!("findIndex: {e:?}"))?,
                "some" => f64t.const_float(1.0),
                _ => f64t.const_float(0.0),
            };
            gen.builder
                .build_store(rp, val)
                .map_err(|e| anyhow!("hof store: {e:?}"))?;
            gen.builder
                .build_unconditional_branch(end)
                .map_err(|e| anyhow!("hof exit: {e:?}"))?;
            gen.builder.position_at_end(cont_bb);
        }
        _ => unreachable!("hof guard"),
    }
    // Latch: i++ → header (length reloaded per iteration above).
    gen.builder
        .build_unconditional_branch(latch)
        .map_err(|e| anyhow!("hof latch: {e:?}"))?;
    gen.builder.position_at_end(latch);
    let cur = gen
        .builder
        .build_load(i64t, idx_ptr, "hof.cur")
        .map_err(|e| anyhow!("hof load: {e:?}"))?;
    let cur = match cur {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("hof counter is not i64: {other:?}"),
    };
    let inc = gen
        .builder
        .build_int_add(cur, i64t.const_int(1, false), "hof.inc")
        .map_err(|e| anyhow!("hof inc: {e:?}"))?;
    gen.builder
        .build_store(idx_ptr, inc)
        .map_err(|e| anyhow!("hof store: {e:?}"))?;
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("hof back: {e:?}"))?;
    gen.builder.position_at_end(end);
    // A throw in any iteration unwinds now (probe the persisted flag).
    gen.emit_throw_check()?;
    match method {
        "map" | "filter" => Ok(Val::Arr(out_base.expect("hof out"))),
        "forEach" => Ok(Val::Num(f64t.const_float(0.0))),
        "find" | "findIndex" | "some" | "every" => {
            let rp = res_ptr.expect("hof result");
            let v = gen
                .builder
                .build_load(f64t, rp, "hof.res.v")
                .map_err(|e| anyhow!("hof load: {e:?}"))?;
            match v {
                inkwell::values::BasicValueEnum::FloatValue(f) => Ok(Val::Num(f)),
                other => anyhow::bail!("hof result is not f64: {other:?}"),
            }
        }
        _ => unreachable!("hof guard"),
    }
}

/// Negative index wraps from the end (`-1` = last).
/// Shared with string slicing (same index semantics).
pub(crate) fn adjust_index_pub<'ctx>(
    gen: &mut Gen<'ctx>,
    i: IntValue<'ctx>,
    len: IntValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    let i64t = gen.context.i64_type();
    let neg = gen
        .builder
        .build_int_compare(IntPredicate::SLT, i, i64t.const_zero(), "adj.neg")
        .map_err(|e| anyhow!("adjust: {e:?}"))?;
    let wrapped = gen
        .builder
        .build_int_add(i, len, "adj.wrap")
        .map_err(|e| anyhow!("adjust: {e:?}"))?;
    let v = gen
        .builder
        .build_select(neg, wrapped, i, "adj.i")
        .map_err(|e| anyhow!("adjust: {e:?}"))?;
    match v {
        inkwell::values::BasicValueEnum::IntValue(x) => Ok(x),
        other => anyhow::bail!("adjust is not i64: {other:?}"),
    }
}

/// Copy `src_data[0..n]` into `dst_data` at running `off_ptr`.
fn copy_range_into<'ctx>(
    gen: &mut Gen<'ctx>,
    src_data: PointerValue<'ctx>,
    src_off: IntValue<'ctx>,
    n: IntValue<'ctx>,
    dst_data: PointerValue<'ctx>,
    off_ptr: PointerValue<'ctx>,
) -> Result<()> {
    let i64t = gen.context.i64_type();
    let parent = gen.current_fn()?;
    let pre = gen.builder.get_insert_block().expect("in block");
    let header = gen.context.append_basic_block(parent, "cc.header");
    let body = gen.context.append_basic_block(parent, "cc.body");
    let exit = gen.context.append_basic_block(parent, "cc.exit");
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("copy loop: {e:?}"))?;
    gen.builder.position_at_end(header);
    let phi = gen
        .builder
        .build_phi(i64t, "cc.i")
        .map_err(|e| anyhow!("copy phi: {e:?}"))?;
    phi.add_incoming(&[(&i64t.const_zero(), pre)]);
    let j = match phi.as_basic_value() {
        inkwell::values::BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("copy counter is not i64: {other:?}"),
    };
    let more = gen
        .builder
        .build_int_compare(IntPredicate::ULT, j, n, "cc.more")
        .map_err(|e| anyhow!("copy cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(more, body, exit)
        .map_err(|e| anyhow!("copy br: {e:?}"))?;
    gen.builder.position_at_end(body);
    let at = gen
        .builder
        .build_int_add(src_off, j, "cc.at")
        .map_err(|e| anyhow!("copy: {e:?}"))?;
    let el = load_unchecked(gen, src_data, at)?;
    let off = load_off(gen, off_ptr)?;
    store_unchecked(gen, dst_data, off, el)?;
    bump_off(gen, off_ptr)?;
    let next = gen
        .builder
        .build_int_add(j, i64t.const_int(1, false), "cc.next")
        .map_err(|e| anyhow!("copy inc: {e:?}"))?;
    phi.add_incoming(&[(&next, body)]);
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("copy back: {e:?}"))?;
    gen.builder.position_at_end(exit);
    Ok(())
}

/// Running-offset helpers for concat fills.
fn load_off<'ctx>(
    gen: &mut Gen<'ctx>,
    off_ptr: PointerValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    let v = gen
        .builder
        .build_load(gen.context.i64_type(), off_ptr, "cc.off")
        .map_err(|e| anyhow!("offset load: {e:?}"))?;
    match v {
        inkwell::values::BasicValueEnum::IntValue(x) => Ok(x),
        other => anyhow::bail!("offset is not i64: {other:?}"),
    }
}

fn bump_off<'ctx>(
    gen: &mut Gen<'ctx>,
    off_ptr: PointerValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    let cur = load_off(gen, off_ptr)?;
    let next = gen
        .builder
        .build_int_add(cur, gen.context.i64_type().const_int(1, false), "cc.next")
        .map_err(|e| anyhow!("offset inc: {e:?}"))?;
    gen.builder
        .build_store(off_ptr, next)
        .map_err(|e| anyhow!("offset store: {e:?}"))?;
    Ok(cur)
}

/// `Array(n)` / `new Array(n | ...items)` + `Array.isArray` entry points
/// live in `expr.rs` (global/keyword dispatch); construction lives here.
pub(crate) fn array_ctor<'ctx>(
    gen: &mut Gen<'ctx>,
    args: &[oxc_ast::ast::Argument<'_>],
) -> Result<Val<'ctx>> {
    let i64t = gen.context.i64_type();
    if args.len() == 1 {
        if let Some(e) = args[0].as_expression() {
            // Single number → zero-filled length (spec: RangeError on
            // non-integers — trap loudly instead).
            if !matches!(e, Expression::ArrayExpression(_)) {
                let n = num_arg(gen, args, 0, "Array")?;
                let len = to_index_pub(gen, n)?;
                // Integer-exactness: trap on fractions.
                let back = gen
                    .builder
                    .build_unsigned_int_to_float(len, gen.context.f64_type(), "ctor.back")
                    .map_err(|e| anyhow!("Array: {e:?}"))?;
                let exact = gen
                    .builder
                    .build_float_compare(FloatPredicate::OEQ, back, n, "ctor.exact")
                    .map_err(|e| anyhow!("Array: {e:?}"))?;
                super::heap::trap_unless(gen, exact, "Array length must be an integer")?;
                let (dst, dst_data) = alloc_array(gen, len)?;
                // Zero-fill.
                let zero = gen.context.f64_type().const_float(0.0);
                let parent = gen.current_fn()?;
                let pre = gen.builder.get_insert_block().expect("in block");
                let header = gen.context.append_basic_block(parent, "ctor.h");
                let body = gen.context.append_basic_block(parent, "ctor.b");
                let exit = gen.context.append_basic_block(parent, "ctor.e");
                gen.builder
                    .build_unconditional_branch(header)
                    .map_err(|e| anyhow!("ctor loop: {e:?}"))?;
                gen.builder.position_at_end(header);
                let phi = gen
                    .builder
                    .build_phi(i64t, "ctor.i")
                    .map_err(|e| anyhow!("ctor phi: {e:?}"))?;
                phi.add_incoming(&[(&i64t.const_zero(), pre)]);
                let j = match phi.as_basic_value() {
                    inkwell::values::BasicValueEnum::IntValue(v) => v,
                    other => anyhow::bail!("ctor counter is not i64: {other:?}"),
                };
                let more = gen
                    .builder
                    .build_int_compare(IntPredicate::ULT, j, len, "ctor.more")
                    .map_err(|e| anyhow!("ctor cmp: {e:?}"))?;
                gen.builder
                    .build_conditional_branch(more, body, exit)
                    .map_err(|e| anyhow!("ctor br: {e:?}"))?;
                gen.builder.position_at_end(body);
                store_unchecked(gen, dst_data, j, zero)?;
                let next = gen
                    .builder
                    .build_int_add(j, i64t.const_int(1, false), "ctor.next")
                    .map_err(|e| anyhow!("ctor inc: {e:?}"))?;
                phi.add_incoming(&[(&next, body)]);
                gen.builder
                    .build_unconditional_branch(header)
                    .map_err(|e| anyhow!("ctor back: {e:?}"))?;
                gen.builder.position_at_end(exit);
                return Ok(Val::Arr(dst));
            }
        }
    }
    // Element list (numbers only — backing is f64).
    let mut vals = Vec::with_capacity(args.len());
    for (k, a) in args.iter().enumerate() {
        let e = super::argument_to_expression(a)?;
        vals.push(super::expect_num(
            gen.compile_expression(e)?,
            &format!("Array arg {k}"),
        )?);
    }
    let len = vals.len() as u64;
    let (dst, dst_data) = alloc_array(gen, i64t.const_int(len, false))?;
    for (k, v) in vals.iter().enumerate() {
        store_unchecked(gen, dst_data, i64t.const_int(k as u64, false), *v)?;
    }
    Ok(Val::Arr(dst))
}
