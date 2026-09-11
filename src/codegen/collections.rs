//! `Set` / `Map`: linear-scan collections on shared array machinery.
//!
//! Representation (typed fast path, zero new runtime):
//! - `Set` = sealed shape `{ items: number[] }`; size = items.length.
//! - `Map` = sealed shape `{ keys: number[], vals: number[] }` kept in
//!   lockstep; insertion-ordered like the spec.
//!
//! Numbers only (`Set<number>`, `Map<number,number>`). Keys use
//! SameValueZero (`NaN` matches `NaN` — implemented as `OEQ || UNO`).
//! `delete` shifts left (order-preserving, unlike swap-remove).
//! Growth reallocs (`(len+1)*8`, copy, swap pointers) — O(n²) worst
//! case, documented; amortized doubling is future work.
//!
//! Method ABI (f64-only, like everything else): `add`/`set` return
//! 1.0 (changed) / 0.0; `has`/`delete` return booleans; `get` returns
//! the value or 0.0 (`undefined`); `clear` returns 0.0. Chaining
//! (`s.add(1).add(2)`) is a clear compile error, not silent breakage.

use anyhow::{anyhow, Result};
use inkwell::values::{BasicValueEnum, FloatValue, IntValue, PointerValue};
use inkwell::{FloatPredicate, IntPredicate};
use oxc_ast::ast::Argument;

use super::array;
use super::heap;
use super::shape::Shape;
use super::{expect_num, Gen, Val, ValKind};

pub(crate) const SET: &str = "Set";
pub(crate) const MAP: &str = "Map";

/// Reserved synthetic-class names (user classes may not take them).
pub(crate) fn is_reserved(name: &str) -> bool {
    matches!(
        name,
        "Set" | "Map" | "Promise" | "Object" | "Function" | "Math" | "console"
    )
}

/// Lazily register the `Set` shape; returns its id.
fn ensure_set(gen: &mut Gen<'_>) -> u32 {
    if let Some(id) = find_shape(gen, SET) {
        return id;
    }
    let id = gen.shapes.len() as u32;
    gen.shapes.push(Shape {
        fields: vec![shape_field("items", ValKind::Arr, None)],
        class: Some(SET.to_string()),
    });
    gen.prune_notes.push("linked synthetic class Set".to_string());
    id
}

/// Lazily register the `Map` shape; returns its id.
fn ensure_map(gen: &mut Gen<'_>) -> u32 {
    if let Some(id) = find_shape(gen, MAP) {
        return id;
    }
    let id = gen.shapes.len() as u32;
    gen.shapes.push(Shape {
        fields: vec![
            shape_field("keys", ValKind::Arr, None),
            shape_field("vals", ValKind::Arr, None),
        ],
        class: Some(MAP.to_string()),
    });
    gen.prune_notes.push("linked synthetic class Map".to_string());
    id
}

fn find_shape(gen: &Gen<'_>, class: &str) -> Option<u32> {
    gen.shapes
        .iter()
        .position(|s| s.class.as_deref() == Some(class))
        .map(|i| i as u32)
}

fn shape_field(name: &str, kind: ValKind, shape: Option<u32>) -> super::shape::Field {
    super::shape::Field {
        name: name.to_string(),
        kind,
        shape,
    }
}

/// Allocate an empty `number[]` of runtime length 0.
fn empty_array<'ctx>(gen: &mut Gen<'ctx>) -> Result<PointerValue<'ctx>> {
    let (sptr, _) = array::alloc_array(gen, gen.context.i64_type().const_zero())?;
    Ok(sptr)
}

/// `new Set()` / `new Set(number[])` (deduped per `add` semantics).
pub(crate) fn lower_new_set<'ctx>(
    gen: &mut Gen<'ctx>,
    args: &[Argument<'_>],
) -> Result<Val<'ctx>> {
    let shape_id = ensure_set(gen);
    let st = gen.shapes[shape_id as usize].llvm_ty(gen);
    let base = heap::ts_alloc(gen, st.size_of().expect("sized"), "set")?;
    let items = empty_array(gen)?;
    let fp = super::shape::field_ptr(gen, st, base, 0, "set.items")?;
    gen.builder
        .build_store(fp, items)
        .map_err(|e| anyhow!("set store: {e:?}"))?;
    if let [a] = args {
        let e = super::argument_to_expression(a)?;
        let src = match gen.compile_expression(e)? {
            Val::Arr(p) => p,
            _ => anyhow::bail!("new Set(x) needs a number[] (got non-array)"),
        };
        // Insert element-wise so duplicates collapse (spec).
        let n = array::len_value(gen, src)?;
        let src_data = array::data_ptr(gen, src)?;
        let i64t = gen.context.i64_type();
        let parent = gen.current_fn()?;
        let pre = gen.builder.get_insert_block().expect("in block");
        let header = gen.context.append_basic_block(parent, "set.init.header");
        let body = gen.context.append_basic_block(parent, "set.init.body");
        let exit = gen.context.append_basic_block(parent, "set.init.exit");
        gen.builder
            .build_unconditional_branch(header)
            .map_err(|e| anyhow!("set init: {e:?}"))?;
        gen.builder.position_at_end(header);
        let phi = gen
            .builder
            .build_phi(i64t, "set.init.i")
            .map_err(|e| anyhow!("set init phi: {e:?}"))?;
        phi.add_incoming(&[(&i64t.const_zero(), pre)]);
        let i = match phi.as_basic_value() {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("set init counter is not i64: {other:?}"),
        };
        let more = gen
            .builder
            .build_int_compare(IntPredicate::ULT, i, n, "set.init.more")
            .map_err(|e| anyhow!("set init cmp: {e:?}"))?;
        gen.builder
            .build_conditional_branch(more, body, exit)
            .map_err(|e| anyhow!("set init br: {e:?}"))?;
        gen.builder.position_at_end(body);
        let el = array::load_unchecked(gen, src_data, i)?;
        set_add(gen, items, el)?;
        let cont = gen.builder.get_insert_block().expect("in add-merge");
        let next = gen
            .builder
            .build_int_add(i, i64t.const_int(1, false), "set.init.next")
            .map_err(|e| anyhow!("set init inc: {e:?}"))?;
        phi.add_incoming(&[(&next, cont)]);
        gen.builder
            .build_unconditional_branch(header)
            .map_err(|e| anyhow!("set init back: {e:?}"))?;
        gen.builder.position_at_end(exit);
    } else if args.len() > 1 {
        anyhow::bail!("new Set() takes 0 or 1 arguments");
    }
    Ok(Val::Obj { ptr: base, shape: shape_id })
}

/// Insert `v` if absent (shared by construction and `add`).
fn set_add<'ctx>(
    gen: &mut Gen<'ctx>,
    items: PointerValue<'ctx>,
    v: FloatValue<'ctx>,
) -> Result<()> {
    let len = array::len_value(gen, items)?;
    let (found, _) = find_key(gen, items, len, v)?;
    let parent = gen.current_fn()?;
    let push = gen.context.append_basic_block(parent, "set.push");
    let done = gen.context.append_basic_block(parent, "set.done");
    gen.builder
        .build_conditional_branch(found, done, push)
        .map_err(|e| anyhow!("set br: {e:?}"))?;
    gen.builder.position_at_end(push);
    push_back(gen, items, v)?;
    gen.builder
        .build_unconditional_branch(done)
        .map_err(|e| anyhow!("set done: {e:?}"))?;
    gen.builder.position_at_end(done);
    Ok(())
}

/// `new Map()` (pairs via `set()` — `[[k,v]]` literals can't nest in
/// f64 backing stores, so there is no literal form).
pub(crate) fn lower_new_map<'ctx>(
    gen: &mut Gen<'ctx>,
    args: &[Argument<'_>],
) -> Result<Val<'ctx>> {
    if !args.is_empty() {
        anyhow::bail!("new Map(...) takes no arguments in V0 (use m.set(k, v))");
    }
    let shape_id = ensure_map(gen);
    let keys = empty_array(gen)?;
    let vals = empty_array(gen)?;
    let st = gen.shapes[shape_id as usize].llvm_ty(gen);
    let base = heap::ts_alloc(gen, st.size_of().expect("sized"), "map")?;
    for (i, arr) in [keys, vals].iter().enumerate() {
        let fp = super::shape::field_ptr(gen, st, base, i as u32, "map.field")?;
        gen.builder
            .build_store(fp, *arr)
            .map_err(|e| anyhow!("map store: {e:?}"))?;
    }
    Ok(Val::Obj { ptr: base, shape: shape_id })
}

/// Copy `n` doubles `src_data` → `dst_data` (shared loop).
fn copy_all<'ctx>(
    gen: &mut Gen<'ctx>,
    src_data: PointerValue<'ctx>,
    dst_data: PointerValue<'ctx>,
    n: IntValue<'ctx>,
) -> Result<()> {
    let i64t = gen.context.i64_type();
    let parent = gen.current_fn()?;
    let pre = gen.builder.get_insert_block().expect("in block");
    let header = gen.context.append_basic_block(parent, "copy.header");
    let body = gen.context.append_basic_block(parent, "copy.body");
    let exit = gen.context.append_basic_block(parent, "copy.exit");
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("copy loop: {e:?}"))?;
    gen.builder.position_at_end(header);
    let phi = gen
        .builder
        .build_phi(i64t, "copy.i")
        .map_err(|e| anyhow!("copy phi: {e:?}"))?;
    phi.add_incoming(&[(&i64t.const_zero(), pre)]);
    let i = match phi.as_basic_value() {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("copy counter is not i64: {other:?}"),
    };
    let more = gen
        .builder
        .build_int_compare(IntPredicate::ULT, i, n, "copy.more")
        .map_err(|e| anyhow!("copy cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(more, body, exit)
        .map_err(|e| anyhow!("copy br: {e:?}"))?;
    gen.builder.position_at_end(body);
    let el = array::load_unchecked(gen, src_data, i)?;
    array::store_unchecked(gen, dst_data, i, el)?;
    let next = gen
        .builder
        .build_int_add(i, i64t.const_int(1, false), "copy.next")
        .map_err(|e| anyhow!("copy inc: {e:?}"))?;
    phi.add_incoming(&[(&next, body)]);
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("copy back: {e:?}"))?;
    gen.builder.position_at_end(exit);
    Ok(())
}

/// SameValueZero for doubles: `a == b || (isNaN(a) && isNaN(b))`.
fn same_value_zero<'ctx>(
    gen: &mut Gen<'ctx>,
    a: FloatValue<'ctx>,
    b: FloatValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    let eq = gen
        .builder
        .build_float_compare(FloatPredicate::OEQ, a, b, "svz.eq")
        .map_err(|e| anyhow!("svz: {e:?}"))?;
    let nan_a = gen
        .builder
        .build_float_compare(FloatPredicate::UNO, a, a, "svz.nan.a")
        .map_err(|e| anyhow!("svz: {e:?}"))?;
    let nan_b = gen
        .builder
        .build_float_compare(FloatPredicate::UNO, b, b, "svz.nan.b")
        .map_err(|e| anyhow!("svz: {e:?}"))?;
    let both = gen
        .builder
        .build_and(nan_a, nan_b, "svz.both")
        .map_err(|e| anyhow!("svz: {e:?}"))?;
    gen.builder
        .build_or(eq, both, "svz")
        .map_err(|e| anyhow!("svz: {e:?}"))
}

/// Linear scan of `keys[0..len]`; returns `(found, idx)` (`-1` if absent).
fn find_key<'ctx>(
    gen: &mut Gen<'ctx>,
    keys: PointerValue<'ctx>,
    len: IntValue<'ctx>,
    key: FloatValue<'ctx>,
) -> Result<(IntValue<'ctx>, IntValue<'ctx>)> {
    let i64t = gen.context.i64_type();
    let keys_data = array::data_ptr(gen, keys)?;
    let parent = gen.current_fn()?;
    let pre = gen.builder.get_insert_block().expect("in block");
    let header = gen.context.append_basic_block(parent, "find.header");
    let body = gen.context.append_basic_block(parent, "find.body");
    let hit = gen.context.append_basic_block(parent, "find.hit");
    let next = gen.context.append_basic_block(parent, "find.next");
    let miss = gen.context.append_basic_block(parent, "find.miss");
    let done = gen.context.append_basic_block(parent, "find.done");

    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("find loop: {e:?}"))?;
    gen.builder.position_at_end(header);
    let phi = gen
        .builder
        .build_phi(i64t, "find.i")
        .map_err(|e| anyhow!("find phi: {e:?}"))?;
    phi.add_incoming(&[(&i64t.const_zero(), pre)]);
    let i = match phi.as_basic_value() {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("find counter is not i64: {other:?}"),
    };
    let more = gen
        .builder
        .build_int_compare(IntPredicate::ULT, i, len, "find.more")
        .map_err(|e| anyhow!("find cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(more, body, miss)
        .map_err(|e| anyhow!("find br: {e:?}"))?;

    gen.builder.position_at_end(body);
    let k = array::load_unchecked(gen, keys_data, i)?;
    let m = same_value_zero(gen, k, key)?;
    gen.builder
        .build_conditional_branch(m, hit, next)
        .map_err(|e| anyhow!("find br: {e:?}"))?;

    gen.builder.position_at_end(hit);
    gen.builder
        .build_unconditional_branch(done)
        .map_err(|e| anyhow!("find done: {e:?}"))?;
    gen.builder.position_at_end(next);
    let inc = gen
        .builder
        .build_int_add(i, i64t.const_int(1, false), "find.inc")
        .map_err(|e| anyhow!("find inc: {e:?}"))?;
    phi.add_incoming(&[(&inc, next)]);
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("find back: {e:?}"))?;

    gen.builder.position_at_end(miss);
    gen.builder
        .build_unconditional_branch(done)
        .map_err(|e| anyhow!("find done: {e:?}"))?;

    gen.builder.position_at_end(done);
    let idx = gen
        .builder
        .build_phi(i64t, "find.idx")
        .map_err(|e| anyhow!("find phi: {e:?}"))?;
    // `i` dominates `hit` (header dominates all paths through the loop),
    // so referencing it here is valid SSA.
    idx.add_incoming(&[(&i, hit), (&i64t.const_int(!0, true), miss)]);
    let found = gen
        .builder
        .build_phi(gen.context.bool_type(), "find.found")
        .map_err(|e| anyhow!("find phi: {e:?}"))?;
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
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("find idx is not i64: {other:?}"),
    };
    let found = match found.as_basic_value() {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("find flag is not i1: {other:?}"),
    };
    Ok((found, idx))
}

/// Grow backing array by one slot and store `v` at the old end,
/// returning the new length. (O(n) realloc — amortized doubling planned.)
pub(crate) fn push_back<'ctx>(
    gen: &mut Gen<'ctx>,
    arr: PointerValue<'ctx>,
    v: FloatValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    let i64t = gen.context.i64_type();
    let len = array::len_value(gen, arr)?;
    let new_len = gen
        .builder
        .build_int_add(len, i64t.const_int(1, false), "push.len")
        .map_err(|e| anyhow!("push: {e:?}"))?;
    let eight = i64t.const_int(8, false);
    let bytes = gen
        .builder
        .build_int_mul(new_len, eight, "push.bytes")
        .map_err(|e| anyhow!("push: {e:?}"))?;
    let total = gen
        .builder
        .build_int_add(bytes, eight, "push.total")
        .map_err(|e| anyhow!("push: {e:?}"))?;
    let new_data = heap::ts_alloc(gen, total, "push.data")?;
    let old_data = array::data_ptr(gen, arr)?;
    copy_all(gen, old_data, new_data, len)?;
    // Swap data pointer + length.
    let st = array::struct_ty(gen);
    let data_p = gen
        .builder
        .build_struct_gep(st, arr, 1, "push.data.p")
        .map_err(|e| anyhow!("push gep: {e:?}"))?;
    gen.builder
        .build_store(data_p, new_data)
        .map_err(|e| anyhow!("push store: {e:?}"))?;
    array::set_len(gen, arr, new_len)?;
    array::store_unchecked(gen, new_data, len, v)?;
    Ok(new_len)
}

/// Shift `[idx+1..len)` left by one (order-preserving delete).
fn shift_left<'ctx>(
    gen: &mut Gen<'ctx>,
    arr: PointerValue<'ctx>,
    idx: IntValue<'ctx>,
    len: IntValue<'ctx>,
) -> Result<()> {
    let i64t = gen.context.i64_type();
    let one = i64t.const_int(1, false);
    let data = array::data_ptr(gen, arr)?;
    let parent = gen.current_fn()?;
    let pre = gen.builder.get_insert_block().expect("in block");
    let header = gen.context.append_basic_block(parent, "shift.header");
    let body = gen.context.append_basic_block(parent, "shift.body");
    let exit = gen.context.append_basic_block(parent, "shift.exit");
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("shift loop: {e:?}"))?;
    gen.builder.position_at_end(header);
    let phi = gen
        .builder
        .build_phi(i64t, "shift.i")
        .map_err(|e| anyhow!("shift phi: {e:?}"))?;
    phi.add_incoming(&[(&idx, pre)]);
    let i = match phi.as_basic_value() {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("shift counter is not i64: {other:?}"),
    };
    // Loop while a successor exists to pull from (i+1 < len).
    let nxt = gen
        .builder
        .build_int_add(i, one, "shift.nxt")
        .map_err(|e| anyhow!("shift inc: {e:?}"))?;
    let cont = gen
        .builder
        .build_int_compare(IntPredicate::ULT, nxt, len, "shift.cont")
        .map_err(|e| anyhow!("shift cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(cont, body, exit)
        .map_err(|e| anyhow!("shift br: {e:?}"))?;
    gen.builder.position_at_end(body);
    let el = array::load_unchecked(gen, data, nxt)?;
    array::store_unchecked(gen, data, i, el)?;
    phi.add_incoming(&[(&nxt, body)]);
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("shift back: {e:?}"))?;
    gen.builder.position_at_end(exit);
    Ok(())
}

/// Field access on synthetic collections: `items`/`keys`/`vals` arrays.
pub(crate) fn field_array<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    shape_id: u32,
    field: &str,
) -> Result<PointerValue<'ctx>> {
    let shape = gen.shapes[shape_id as usize].clone();
    let idx = shape.index(field).expect("synthetic shape");
    let st = shape.llvm_ty(gen);
    let fp = super::shape::field_ptr(gen, st, base, idx as u32, "coll.field")?;
    let v = gen
        .builder
        .build_load(
            gen.context.ptr_type(inkwell::AddressSpace::default()),
            fp,
            "coll.arr",
        )
        .map_err(|e| anyhow!("coll load: {e:?}"))?;
    match v {
        BasicValueEnum::PointerValue(p) => Ok(p),
        other => anyhow::bail!("collection backing is not ptr: {other:?}"),
    }
}

fn num_arg<'ctx>(
    gen: &mut Gen<'ctx>,
    args: &[Argument<'_>],
    i: usize,
    what: &str,
) -> Result<FloatValue<'ctx>> {
    args.get(i).ok_or_else(|| anyhow!("{what} expects more arguments"))?;
    let e = super::argument_to_expression(&args[i])?;
    expect_num(gen.compile_expression(e)?, what)
}

fn one<'ctx>(gen: &Gen<'ctx>) -> FloatValue<'ctx> {
    gen.context.f64_type().const_float(1.0)
}

fn zero<'ctx>(gen: &Gen<'ctx>) -> FloatValue<'ctx> {
    gen.context.f64_type().const_float(0.0)
}

/// Lower `set.*(...)` with a statically-known `Set` shape.
pub(crate) fn lower_set_method<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    shape_id: u32,
    method: &str,
    args: &[Argument<'_>],
) -> Result<Val<'ctx>> {
    let items = field_array(gen, base, shape_id, "items")?;
    let len = array::len_value(gen, items)?;
    let one_f = one(gen);
    let zero_f = zero(gen);
    match method {
        "add" => {
            let v = num_arg(gen, args, 0, "Set.add")?;
            set_add(gen, items, v)?;
            // 1.0 added-or-present (chain with .has() for presence).
            Ok(Val::Num(one_f))
        }
        "has" => {
            let v = num_arg(gen, args, 0, "Set.has")?;
            let (found, _) = find_key(gen, items, len, v)?;
            let f = gen
                .builder
                .build_unsigned_int_to_float(found, gen.context.f64_type(), "set.has")
                .map_err(|e| anyhow!("set has: {e:?}"))?;
            Ok(Val::Num(f))
        }
        "delete" => {
            let v = num_arg(gen, args, 0, "Set.delete")?;
            let (found, idx) = find_key(gen, items, len, v)?;
            let parent = gen.current_fn()?;
            let hit = gen.context.append_basic_block(parent, "set.del.hit");
            let done = gen.context.append_basic_block(parent, "set.del.done");
            gen.builder
                .build_conditional_branch(found, hit, done)
                .map_err(|e| anyhow!("set br: {e:?}"))?;
            gen.builder.position_at_end(hit);
            shift_left(gen, items, idx, len)?;
            let i64t = gen.context.i64_type();
            let shorter = gen
                .builder
                .build_int_sub(len, i64t.const_int(1, false), "set.shrink")
                .map_err(|e| anyhow!("set shrink: {e:?}"))?;
            array::set_len(gen, items, shorter)?;
            gen.builder
                .build_unconditional_branch(done)
                .map_err(|e| anyhow!("set done: {e:?}"))?;
            gen.builder.position_at_end(done);
            let f = gen
                .builder
                .build_unsigned_int_to_float(found, gen.context.f64_type(), "set.del")
                .map_err(|e| anyhow!("set del: {e:?}"))?;
            Ok(Val::Num(f))
        }
        "clear" => {
            array::set_len(gen, items, gen.context.i64_type().const_zero())?;
            Ok(Val::Num(zero_f))
        }
        _ => anyhow::bail!("Set has no method `{method}` (add/has/delete/clear, .size)"),
    }
}

/// Lower `map.*(...)` with a statically-known `Map` shape.
pub(crate) fn lower_map_method<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    shape_id: u32,
    method: &str,
    args: &[Argument<'_>],
) -> Result<Val<'ctx>> {
    let keys = field_array(gen, base, shape_id, "keys")?;
    let vals = field_array(gen, base, shape_id, "vals")?;
    let len = array::len_value(gen, keys)?;
    let one_f = one(gen);
    let zero_f = zero(gen);
    match method {
        "set" => {
            let k = num_arg(gen, args, 0, "Map.set")?;
            let v = num_arg(gen, args, 1, "Map.set")?;
            let (found, idx) = find_key(gen, keys, len, k)?;
            let parent = gen.current_fn()?;
            let hit = gen.context.append_basic_block(parent, "map.set.hit");
            let miss = gen.context.append_basic_block(parent, "map.set.miss");
            let done = gen.context.append_basic_block(parent, "map.set.done");
            gen.builder
                .build_conditional_branch(found, hit, miss)
                .map_err(|e| anyhow!("map br: {e:?}"))?;
            gen.builder.position_at_end(hit);
            let vals_data = array::data_ptr(gen, vals)?;
            array::store_unchecked(gen, vals_data, idx, v)?;
            gen.builder
                .build_unconditional_branch(done)
                .map_err(|e| anyhow!("map done: {e:?}"))?;
            gen.builder.position_at_end(miss);
            push_back(gen, keys, k)?;
            push_back(gen, vals, v)?;
            gen.builder
                .build_unconditional_branch(done)
                .map_err(|e| anyhow!("map done: {e:?}"))?;
            gen.builder.position_at_end(done);
            Ok(Val::Num(one_f))
        }
        "get" => {
            let k = num_arg(gen, args, 0, "Map.get")?;
            let (found, idx) = find_key(gen, keys, len, k)?;
            let parent = gen.current_fn()?;
            let hit = gen.context.append_basic_block(parent, "map.get.hit");
            let miss = gen.context.append_basic_block(parent, "map.get.miss");
            let done = gen.context.append_basic_block(parent, "map.get.done");
            gen.builder
                .build_conditional_branch(found, hit, miss)
                .map_err(|e| anyhow!("map br: {e:?}"))?;
            gen.builder.position_at_end(hit);
            let vals_data = array::data_ptr(gen, vals)?;
            let hv = array::load_unchecked(gen, vals_data, idx)?;
            gen.builder
                .build_unconditional_branch(done)
                .map_err(|e| anyhow!("map done: {e:?}"))?;
            let hit_end = gen.builder.get_insert_block().expect("hit end");
            gen.builder.position_at_end(miss);
            gen.builder
                .build_unconditional_branch(done)
                .map_err(|e| anyhow!("map done: {e:?}"))?;
            let miss_end = gen.builder.get_insert_block().expect("miss end");
            gen.builder.position_at_end(done);
            let phi = gen
                .builder
                .build_phi(gen.context.f64_type(), "map.get")
                .map_err(|e| anyhow!("map phi: {e:?}"))?;
            phi.add_incoming(&[(&hv, hit_end), (&zero_f, miss_end)]);
            match phi.as_basic_value() {
                BasicValueEnum::FloatValue(f) => Ok(Val::Num(f)),
                other => anyhow::bail!("map get is not f64: {other:?}"),
            }
        }
        "has" => {
            let k = num_arg(gen, args, 0, "Map.has")?;
            let (found, _) = find_key(gen, keys, len, k)?;
            let f = gen
                .builder
                .build_unsigned_int_to_float(found, gen.context.f64_type(), "map.has")
                .map_err(|e| anyhow!("map has: {e:?}"))?;
            Ok(Val::Num(f))
        }
        "delete" => {
            let k = num_arg(gen, args, 0, "Map.delete")?;
            let (found, idx) = find_key(gen, keys, len, k)?;
            let parent = gen.current_fn()?;
            let hit = gen.context.append_basic_block(parent, "map.del.hit");
            let done = gen.context.append_basic_block(parent, "map.del.done");
            gen.builder
                .build_conditional_branch(found, hit, done)
                .map_err(|e| anyhow!("map br: {e:?}"))?;
            gen.builder.position_at_end(hit);
            shift_left(gen, keys, idx, len)?;
            shift_left(gen, vals, idx, len)?;
            let i64t = gen.context.i64_type();
            let shorter = gen
                .builder
                .build_int_sub(len, i64t.const_int(1, false), "map.shrink")
                .map_err(|e| anyhow!("map shrink: {e:?}"))?;
            array::set_len(gen, keys, shorter)?;
            array::set_len(gen, vals, shorter)?;
            gen.builder
                .build_unconditional_branch(done)
                .map_err(|e| anyhow!("map done: {e:?}"))?;
            gen.builder.position_at_end(done);
            let f = gen
                .builder
                .build_unsigned_int_to_float(found, gen.context.f64_type(), "map.del")
                .map_err(|e| anyhow!("map del: {e:?}"))?;
            Ok(Val::Num(f))
        }
        "clear" => {
            let z = gen.context.i64_type().const_zero();
            array::set_len(gen, keys, z)?;
            array::set_len(gen, vals, z)?;
            Ok(Val::Num(zero_f))
        }
        _ => anyhow::bail!("Map has no method `{method}` (set/get/has/delete/clear, .size)"),
    }
}

/// Backing `items` array of a `Set` value (for `for-of`).
pub(crate) fn set_items<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    shape_id: u32,
) -> Result<PointerValue<'ctx>> {
    field_array(gen, base, shape_id, "items")
}

/// `(keys, vals)` backing arrays of a `Map` value (for `for-of`).
pub(crate) fn map_arrays<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    shape_id: u32,
) -> Result<(PointerValue<'ctx>, PointerValue<'ctx>)> {
    Ok((
        field_array(gen, base, shape_id, "keys")?,
        field_array(gen, base, shape_id, "vals")?,
    ))
}

/// `.size` for Set/Map (spec: accessor property — a load, not a call).
pub(crate) fn lower_size<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    shape_id: u32,
) -> Result<FloatValue<'ctx>> {
    let arr = field_array(gen, base, shape_id, "items")
        .or_else(|_| field_array(gen, base, shape_id, "keys"))?;
    let len = array::len_value(gen, arr)?;
    gen.builder
        .build_unsigned_int_to_float(len, gen.context.f64_type(), "coll.size")
        .map_err(|e| anyhow!("size: {e:?}"))
}

/// `Set(n) {a, b}` / `Map(n) {k => v}` (Node-like).
pub(crate) fn print_coll<'ctx>(
    gen: &mut Gen<'ctx>,
    prefix: &str,
    base: PointerValue<'ctx>,
    shape_id: u32,
    last: bool,
    is_set: bool,
) -> Result<()> {
    let printf = gen.printf_fn();
    let arr = field_array(gen, base, shape_id, if is_set { "items" } else { "keys" })?;
    let len = array::len_value(gen, arr)?;
    let len_f = gen
        .builder
        .build_unsigned_int_to_float(len, gen.context.f64_type(), "coll.n")
        .map_err(|e| anyhow!("size: {e:?}"))?;
    let head = if is_set { "Set(" } else { "Map(" };
    let fmt = gen
        .builder
        .build_global_string_ptr(format!("{prefix}{head}%g) {{").as_str(), "fmt.coll.open")
        .map_err(|e| anyhow!("fmt: {e:?}"))?;
    gen.builder
        .build_call(
            printf,
            &[fmt.as_pointer_value().into(), len_f.into()],
            "coll.open",
        )
        .map_err(|e| anyhow!("printf: {e:?}"))?;

    // Element loop with first/sep handling via index compare.
    let i64t = gen.context.i64_type();
    let parent = gen.current_fn()?;
    let pre = gen.builder.get_insert_block().expect("in block");
    let header = gen.context.append_basic_block(parent, "coll.header");
    let body = gen.context.append_basic_block(parent, "coll.body");
    let exit = gen.context.append_basic_block(parent, "coll.exit");
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("coll loop: {e:?}"))?;
    gen.builder.position_at_end(header);
    let phi = gen
        .builder
        .build_phi(i64t, "coll.i")
        .map_err(|e| anyhow!("coll phi: {e:?}"))?;
    phi.add_incoming(&[(&i64t.const_zero(), pre)]);
    let i = match phi.as_basic_value() {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("coll counter is not i64: {other:?}"),
    };
    let more = gen
        .builder
        .build_int_compare(IntPredicate::ULT, i, len, "coll.more")
        .map_err(|e| anyhow!("coll cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(more, body, exit)
        .map_err(|e| anyhow!("coll br: {e:?}"))?;
    gen.builder.position_at_end(body);
    // ", " before every element except the first.
    let first = gen
        .builder
        .build_int_compare(IntPredicate::EQ, i, i64t.const_zero(), "coll.first")
        .map_err(|e| anyhow!("coll cmp: {e:?}"))?;
    let no_sep = gen.context.append_basic_block(parent, "coll.no_sep");
    let do_sep = gen.context.append_basic_block(parent, "coll.do_sep");
    let emit = gen.context.append_basic_block(parent, "coll.emit");
    gen.builder
        .build_conditional_branch(first, no_sep, do_sep)
        .map_err(|e| anyhow!("coll br: {e:?}"))?;
    gen.builder.position_at_end(do_sep);
    let fmt_sep = gen
        .builder
        .build_global_string_ptr(", ", "fmt.coll.sep")
        .map_err(|e| anyhow!("fmt: {e:?}"))?;
    gen.builder
        .build_call(printf, &[fmt_sep.as_pointer_value().into()], "coll.sep")
        .map_err(|e| anyhow!("printf: {e:?}"))?;
    gen.builder
        .build_unconditional_branch(emit)
        .map_err(|e| anyhow!("coll emit: {e:?}"))?;
    gen.builder.position_at_end(no_sep);
    gen.builder
        .build_unconditional_branch(emit)
        .map_err(|e| anyhow!("coll emit: {e:?}"))?;
    gen.builder.position_at_end(emit);
    if is_set {
        let data = array::data_ptr(gen, arr)?;
        let el = array::load_unchecked(gen, data, i)?;
        let fmt_el = gen
            .builder
            .build_global_string_ptr("%g", "fmt.coll.el")
            .map_err(|e| anyhow!("fmt: {e:?}"))?;
        gen.builder
            .build_call(
                printf,
                &[fmt_el.as_pointer_value().into(), el.into()],
                "coll.el",
            )
            .map_err(|e| anyhow!("printf: {e:?}"))?;
    } else {
        let keys_data = array::data_ptr(gen, arr)?;
        let k = array::load_unchecked(gen, keys_data, i)?;
        let vals = field_array(gen, base, shape_id, "vals")?;
        let vals_data = array::data_ptr(gen, vals)?;
        let v = array::load_unchecked(gen, vals_data, i)?;
        let fmt_kv = gen
            .builder
            .build_global_string_ptr("%g => %g", "fmt.coll.kv")
            .map_err(|e| anyhow!("fmt: {e:?}"))?;
        gen.builder
            .build_call(
                printf,
                &[fmt_kv.as_pointer_value().into(), k.into(), v.into()],
                "coll.kv",
            )
            .map_err(|e| anyhow!("printf: {e:?}"))?;
    }
    let next = gen
        .builder
        .build_int_add(i, i64t.const_int(1, false), "coll.next")
        .map_err(|e| anyhow!("coll inc: {e:?}"))?;
    phi.add_incoming(&[(&next, emit)]);
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("coll back: {e:?}"))?;
    gen.builder.position_at_end(exit);
    let tail = if last { "}\n" } else { "} " };
    let fmt_close = gen
        .builder
        .build_global_string_ptr(tail, "fmt.coll.close")
        .map_err(|e| anyhow!("fmt: {e:?}"))?;
    gen.builder
        .build_call(
            printf,
            &[fmt_close.as_pointer_value().into()],
            "coll.close",
        )
        .map_err(|e| anyhow!("printf: {e:?}"))?;
    Ok(())
}
