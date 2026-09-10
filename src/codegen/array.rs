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
use oxc_ast::ast::{ArrayExpression, AssignmentOperator, ComputedMemberExpression};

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
    let off_ptr = gen.alloca_entry("spread.off")?;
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
fn copy_into<'ctx>(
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
    let grown = gen
        .builder
        .build_int_add(off, n, "spread.grown")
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
