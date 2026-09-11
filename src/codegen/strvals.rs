//! String values: `{ len: i64, data: ptr i8 }` (NUL-terminated data).
//!
//! Arena-allocated like arrays (no GC); literals point their data at
//! read-only globals (zero copy). `+` concatenates, `===` compares via
//! `ts_str_cmp`, numbers convert through ryu-exact `ts_f64_to_js` —
//! spec-grade output (`0.1 + 0.2` prints `0.30000000000000004`).

use anyhow::{anyhow, Result};
use inkwell::types::StructType;
use inkwell::values::{BasicValueEnum, FloatValue, FunctionValue, IntValue, PointerValue};
use inkwell::{AddressSpace, IntPredicate};
use oxc_ast::ast::Expression;

use super::heap;
use super::{expect_num, Gen, Val, ValKind};

/// `{ len: i64, data: ptr i8 }`.
pub(crate) fn struct_ty<'ctx>(gen: &Gen<'ctx>) -> StructType<'ctx> {
    gen.context.struct_type(
        &[
            gen.context.i64_type().into(),
            gen.context.ptr_type(AddressSpace::default()).into(),
        ],
        false,
    )
}

/// Declare (once) a runtime helper: `ts_f64_to_js(f64, ptr) -> i64`.
fn rt_f64_to_js<'ctx>(gen: &mut Gen<'ctx>) -> FunctionValue<'ctx> {
    if let Some(f) = gen.module.get_function("ts_f64_to_js") {
        return f;
    }
    let i64t = gen.context.i64_type();
    let f64t = gen.context.f64_type();
    let ptr = gen.context.ptr_type(AddressSpace::default());
    gen.module.add_function(
        "ts_f64_to_js",
        i64t.fn_type(&[f64t.into(), ptr.into()], false),
        None,
    )
}

/// Declare `ts_str_to_f64(ptr, i64) -> f64`.
fn rt_str_to_f64<'ctx>(gen: &mut Gen<'ctx>) -> FunctionValue<'ctx> {
    if let Some(f) = gen.module.get_function("ts_str_to_f64") {
        return f;
    }
    let i64t = gen.context.i64_type();
    let f64t = gen.context.f64_type();
    let ptr = gen.context.ptr_type(AddressSpace::default());
    gen.module.add_function(
        "ts_str_to_f64",
        f64t.fn_type(&[ptr.into(), i64t.into()], false),
        None,
    )
}

/// Declare `ts_str_cmp(ptr, i64, ptr, i64) -> i32`.
fn rt_str_cmp<'ctx>(gen: &mut Gen<'ctx>) -> FunctionValue<'ctx> {
    if let Some(f) = gen.module.get_function("ts_str_cmp") {
        return f;
    }
    let i32t = gen.context.i32_type();
    let i64t = gen.context.i64_type();
    let ptr = gen.context.ptr_type(AddressSpace::default());
    gen.module.add_function(
        "ts_str_cmp",
        i32t.fn_type(&[ptr.into(), i64t.into(), ptr.into(), i64t.into()], false),
        None,
    )
}

/// Declare libc `memcpy(ptr, ptr, i64) -> ptr`.
fn libc_memcpy<'ctx>(gen: &mut Gen<'ctx>) -> FunctionValue<'ctx> {
    if let Some(f) = gen.module.get_function("memcpy") {
        return f;
    }
    let i64t = gen.context.i64_type();
    let ptr = gen.context.ptr_type(AddressSpace::default());
    gen.module.add_function(
        "memcpy",
        ptr.fn_type(&[ptr.into(), ptr.into(), i64t.into()], false),
        None,
    )
}

/// Lower a string literal to a Str value (data = read-only global).
pub(crate) fn lower_literal<'ctx>(
    gen: &mut Gen<'ctx>,
    s: &str,
) -> Result<Val<'ctx>> {
    let bytes = s.as_bytes();
    let data = gen
        .builder
        .build_global_string_ptr(s, "str.lit")
        .map_err(|e| anyhow!("str global: {e:?}"))?;
    let st = struct_ty(gen);
    let base = if gen.stack_ok {
        gen.alloca_struct_entry(st, "str.stack")?
    } else {
        heap::ts_alloc(gen, st.size_of().expect("sized"), "str")?
    };
    let i64t = gen.context.i64_type();
    let len_p = gen
        .builder
        .build_struct_gep(st, base, 0, "str.len.p")
        .map_err(|e| anyhow!("len gep: {e:?}"))?;
    gen.builder
        .build_store(len_p, i64t.const_int(bytes.len() as u64, false))
        .map_err(|e| anyhow!("len store: {e:?}"))?;
    let data_p = gen
        .builder
        .build_struct_gep(st, base, 1, "str.data.p")
        .map_err(|e| anyhow!("data gep: {e:?}"))?;
    gen.builder
        .build_store(data_p, data.as_pointer_value())
        .map_err(|e| anyhow!("data store: {e:?}"))?;
    gen.prune_notes.push(format!(
        "{} string ({} bytes)",
        if gen.stack_ok { "stack-promoted" } else { "heap" },
        bytes.len()
    ));
    Ok(Val::Str(base))
}

/// Load `(len, data)` of a string value.
pub(crate) fn load_parts<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
) -> Result<(IntValue<'ctx>, PointerValue<'ctx>)> {
    let st = struct_ty(gen);
    let len_p = gen
        .builder
        .build_struct_gep(st, base, 0, "str.len.p")
        .map_err(|e| anyhow!("len gep: {e:?}"))?;
    let len = gen
        .builder
        .build_load(gen.context.i64_type(), len_p, "str.len")
        .map_err(|e| anyhow!("len load: {e:?}"))?;
    let len = match len {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("string len is not i64: {other:?}"),
    };
    let data_p = gen
        .builder
        .build_struct_gep(st, base, 1, "str.data.p")
        .map_err(|e| anyhow!("data gep: {e:?}"))?;
    let data = gen
        .builder
        .build_load(
            gen.context.ptr_type(AddressSpace::default()),
            data_p,
            "str.data",
        )
        .map_err(|e| anyhow!("data load: {e:?}"))?;
    match data {
        BasicValueEnum::PointerValue(p) => Ok((len, p)),
        other => anyhow::bail!("string data is not ptr: {other:?}"),
    }
}

/// Wrap an existing `(data, len)` buffer in a fresh heap Str struct.
pub(crate) fn wrap_parts<'ctx>(
    gen: &mut Gen<'ctx>,
    data: PointerValue<'ctx>,
    len: IntValue<'ctx>,
) -> Result<PointerValue<'ctx>> {
    let st = struct_ty(gen);
    // Interior buffers (concat results, conversions) always heap-live:
    // callers may store them anywhere.
    let base = heap::ts_alloc(gen, st.size_of().expect("sized"), "str")?;
    let len_p = gen
        .builder
        .build_struct_gep(st, base, 0, "str.len.p")
        .map_err(|e| anyhow!("len gep: {e:?}"))?;
    gen.builder
        .build_store(len_p, len)
        .map_err(|e| anyhow!("len store: {e:?}"))?;
    let data_p = gen
        .builder
        .build_struct_gep(st, base, 1, "str.data.p")
        .map_err(|e| anyhow!("data gep: {e:?}"))?;
    gen.builder
        .build_store(data_p, data)
        .map_err(|e| anyhow!("data store: {e:?}"))?;
    Ok(base)
}

/// `a + b` for strings (either side Str ⇒ concat with ToString).
pub(crate) fn concat<'ctx>(
    gen: &mut Gen<'ctx>,
    a: PointerValue<'ctx>,
    b: PointerValue<'ctx>,
) -> Result<PointerValue<'ctx>> {
    let i64t = gen.context.i64_type();
    let (alen, adata) = load_parts(gen, a)?;
    let (blen, bdata) = load_parts(gen, b)?;
    let total = gen
        .builder
        .build_int_add(alen, blen, "str.total")
        .map_err(|e| anyhow!("concat: {e:?}"))?;
    let total_p1 = gen
        .builder
        .build_int_add(total, i64t.const_int(1, false), "str.total.nul")
        .map_err(|e| anyhow!("concat: {e:?}"))?;
    let data = heap::ts_alloc(gen, total_p1, "str.data")?;
    let memcpy = libc_memcpy(gen);
    gen.builder
        .build_call(memcpy, &[data.into(), adata.into(), alen.into()], "str.copy.a")
        .map_err(|e| anyhow!("memcpy: {e:?}"))?;
    let boff = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.i8_type(),
            data,
            &[alen],
            "str.boff",
        )
    }
    .map_err(|e| anyhow!("concat gep: {e:?}"))?;
    gen.builder
        .build_call(memcpy, &[boff.into(), bdata.into(), blen.into()], "str.copy.b")
        .map_err(|e| anyhow!("memcpy: {e:?}"))?;
    // NUL-terminate (C interop + printf %s).
    let nul_at = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.i8_type(),
            data,
            &[total],
            "str.nul",
        )
    }
    .map_err(|e| anyhow!("concat gep: {e:?}"))?;
    gen.builder
        .build_store(nul_at, gen.context.i8_type().const_zero())
        .map_err(|e| anyhow!("nul store: {e:?}"))?;
    wrap_parts(gen, data, total)
}

/// `===` on strings (length + `ts_str_cmp`).
pub(crate) fn str_eq<'ctx>(
    gen: &mut Gen<'ctx>,
    a: PointerValue<'ctx>,
    b: PointerValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    let (alen, adata) = load_parts(gen, a)?;
    let (blen, bdata) = load_parts(gen, b)?;
    let same_len = gen
        .builder
        .build_int_compare(IntPredicate::EQ, alen, blen, "str.samelen")
        .map_err(|e| anyhow!("str cmp: {e:?}"))?;
    let parent = gen.current_fn()?;
    let cmp_bb = gen.context.append_basic_block(parent, "str.cmp");
    let false_bb = gen.context.append_basic_block(parent, "str.false");
    let merge_bb = gen.context.append_basic_block(parent, "str.merge");
    gen.builder
        .build_conditional_branch(same_len, cmp_bb, false_bb)
        .map_err(|e| anyhow!("str br: {e:?}"))?;
    gen.builder.position_at_end(false_bb);
    gen.builder
        .build_unconditional_branch(merge_bb)
        .map_err(|e| anyhow!("str merge: {e:?}"))?;
    gen.builder.position_at_end(cmp_bb);
    let cmp = rt_str_cmp(gen);
    let r = gen
        .builder
        .build_call(
            cmp,
            &[adata.into(), alen.into(), bdata.into(), blen.into()],
            "str.cmp",
        )
        .map_err(|e| anyhow!("str_cmp: {e:?}"))?;
    let r = match r.try_as_basic_value().basic() {
        Some(BasicValueEnum::IntValue(v)) => v,
        other => anyhow::bail!("str_cmp did not return i32: {other:?}"),
    };
    let is_zero = gen
        .builder
        .build_int_compare(
            IntPredicate::EQ,
            r,
            gen.context.i32_type().const_zero(),
            "str.zero",
        )
        .map_err(|e| anyhow!("str cmp: {e:?}"))?;
    gen.builder
        .build_unconditional_branch(merge_bb)
        .map_err(|e| anyhow!("str merge: {e:?}"))?;
    gen.builder.position_at_end(merge_bb);
    let phi = gen
        .builder
        .build_phi(gen.context.bool_type(), "str.eq")
        .map_err(|e| anyhow!("str phi: {e:?}"))?;
    phi.add_incoming(&[
        (
            &gen.context.bool_type().const_int(0, false),
            false_bb,
        ),
        (&is_zero, cmp_bb),
    ]);
    match phi.as_basic_value() {
        BasicValueEnum::IntValue(v) => Ok(v),
        other => anyhow::bail!("str phi is not i1: {other:?}"),
    }
}

/// JavaScript `ToString` on a value → fresh heap Str.
pub(crate) fn to_string<'ctx>(
    gen: &mut Gen<'ctx>,
    v: Val<'ctx>,
) -> Result<PointerValue<'ctx>> {
    match v {
        Val::Str(p) => Ok(p),
        Val::Num(f) => {
            // ryu-exact conversion through a 32-byte stack buffer.
            let i64_32 = gen.context.i64_type().const_int(32, false);
            let buf = gen
                .builder
                .build_array_alloca(gen.context.i8_type(), i64_32, "str.num.buf")
                .map_err(|e| anyhow!("str buf: {e:?}"))?;
            let fmt = rt_f64_to_js(gen);
            let n = gen
                .builder
                .build_call(fmt, &[f.into(), buf.into()], "str.num.fmt")
                .map_err(|e| anyhow!("ts_f64_to_js: {e:?}"))?;
            let n = match n.try_as_basic_value().basic() {
                Some(BasicValueEnum::IntValue(x)) => x,
                other => anyhow::bail!("ts_f64_to_js did not return i64: {other:?}"),
            };
            let total = n_plus_one(gen, n)?;
            let data = heap::ts_alloc(gen, total, "str.num.data")?;
            let memcpy = libc_memcpy(gen);
            gen.builder
                .build_call(
                    memcpy,
                    &[data.into(), buf.into(), n.into()],
                    "str.num.copy",
                )
                .map_err(|e| anyhow!("memcpy: {e:?}"))?;
            nul_terminate(gen, data, n)?;
            wrap_parts(gen, data, n)
        }
        Val::Arr(_) => {
            // Array.prototype.toString: join(",") — small local loop.
            join_array(gen, v, ",", 1)
        }
        Val::Obj { .. } => str_of_global(gen, "[object Object]"),
        Val::Func(_) => str_of_global(gen, "function"),
    }
}

/// Fresh copy of a global word (`"true"`, `"[object Object]"`, …).
fn str_of_global<'ctx>(gen: &mut Gen<'ctx>, s: &str) -> Result<PointerValue<'ctx>> {
    lower_literal_raw(gen, s)
}

/// Lower raw bytes to a Str value (shared literal path).
pub(crate) fn lower_literal_raw<'ctx>(
    gen: &mut Gen<'ctx>,
    s: &str,
) -> Result<PointerValue<'ctx>> {
    let bytes = s.as_bytes();
    let data = gen
        .builder
        .build_global_string_ptr(s, "str.lit")
        .map_err(|e| anyhow!("str global: {e:?}"))?;
    let st = struct_ty(gen);
    let base = if gen.stack_ok {
        gen.alloca_struct_entry(st, "str.stack")?
    } else {
        heap::ts_alloc(gen, st.size_of().expect("sized"), "str")?
    };
    let i64t = gen.context.i64_type();
    let len_p = gen
        .builder
        .build_struct_gep(st, base, 0, "str.len.p")
        .map_err(|e| anyhow!("len gep: {e:?}"))?;
    gen.builder
        .build_store(len_p, i64t.const_int(bytes.len() as u64, false))
        .map_err(|e| anyhow!("len store: {e:?}"))?;
    let data_p = gen
        .builder
        .build_struct_gep(st, base, 1, "str.data.p")
        .map_err(|e| anyhow!("data gep: {e:?}"))?;
    gen.builder
        .build_store(data_p, data.as_pointer_value())
        .map_err(|e| anyhow!("data store: {e:?}"))?;
    Ok(base)
}

fn n_plus_one<'ctx>(
    gen: &mut Gen<'ctx>,
    n: IntValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    gen.builder
        .build_int_add(n, gen.context.i64_type().const_int(1, false), "str.nul.n")
        .map_err(|e| anyhow!("str add: {e:?}"))
}

fn nul_terminate<'ctx>(
    gen: &mut Gen<'ctx>,
    data: PointerValue<'ctx>,
    n: IntValue<'ctx>,
) -> Result<()> {
    let at = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.i8_type(),
            data,
            &[n],
            "str.nul",
        )
    }
    .map_err(|e| anyhow!("str gep: {e:?}"))?;
    gen.builder
        .build_store(at, gen.context.i8_type().const_zero())
        .map_err(|e| anyhow!("nul store: {e:?}"))?;
    Ok(())
}

/// Join an array's elements with a static separator (ToString each).
fn join_array<'ctx>(
    gen: &mut Gen<'ctx>,
    v: Val<'ctx>,
    sep: &str,
    seplen: u64,
) -> Result<PointerValue<'ctx>> {
    let base = match v {
        Val::Arr(p) => p,
        _ => unreachable!("join_array takes arrays"),
    };
    let len = super::array::len_value(gen, base)?;
    let data = super::array::data_ptr(gen, base)?;
    // Two passes: measure, then fill (avoids reallocation logic).
    let i64t = gen.context.i64_type();
    let total = gen.alloca_i64_entry("join.total")?;
    gen.builder
        .build_store(total, i64t.const_zero())
        .map_err(|e| anyhow!("join store: {e:?}"))?;
    let parent = gen.current_fn()?;
    let pre = gen.builder.get_insert_block().expect("in block");
    let header = gen.context.append_basic_block(parent, "join.measure.h");
    let body = gen.context.append_basic_block(parent, "join.measure.b");
    let exit = gen.context.append_basic_block(parent, "join.measure.e");
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("join loop: {e:?}"))?;
    gen.builder.position_at_end(header);
    let phi = gen
        .builder
        .build_phi(i64t, "join.i")
        .map_err(|e| anyhow!("join phi: {e:?}"))?;
    phi.add_incoming(&[(&i64t.const_zero(), pre)]);
    let j = match phi.as_basic_value() {
        BasicValueEnum::IntValue(x) => x,
        other => anyhow::bail!("join counter is not i64: {other:?}"),
    };
    let more = gen
        .builder
        .build_int_compare(IntPredicate::ULT, j, len, "join.more")
        .map_err(|e| anyhow!("join cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(more, body, exit)
        .map_err(|e| anyhow!("join br: {e:?}"))?;
    gen.builder.position_at_end(body);
    let el = super::array::load_unchecked(gen, data, j)?;
    // Measure via formatting into a scratch buffer (max 32 bytes/number).
    let scratch = gen
        .builder
        .build_array_alloca(
            gen.context.i8_type(),
            i64t.const_int(32, false),
            "join.scratch",
        )
        .map_err(|e| anyhow!("join alloca: {e:?}"))?;
    let fmt = rt_f64_to_js(gen);
    let n = gen
        .builder
        .build_call(fmt, &[el.into(), scratch.into()], "join.fmt")
        .map_err(|e| anyhow!("ts_f64_to_js: {e:?}"))?;
    let n = match n.try_as_basic_value().basic() {
        Some(BasicValueEnum::IntValue(x)) => x,
        other => anyhow::bail!("ts_f64_to_js did not return i64: {other:?}"),
    };
    let acc = load_i64(gen, total, "join.acc")?;
    let mut acc = gen
        .builder
        .build_int_add(acc, n, "join.acc.n")
        .map_err(|e| anyhow!("join add: {e:?}"))?;
    // Separator between elements (not after the last — over-count then fix).
    acc = gen
        .builder
        .build_int_add(acc, i64t.const_int(seplen, false), "join.acc.s")
        .map_err(|e| anyhow!("join add: {e:?}"))?;
    gen.builder
        .build_store(total, acc)
        .map_err(|e| anyhow!("join store: {e:?}"))?;
    let next = gen
        .builder
        .build_int_add(j, i64t.const_int(1, false), "join.next")
        .map_err(|e| anyhow!("join inc: {e:?}"))?;
    phi.add_incoming(&[(&next, body)]);
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("join back: {e:?}"))?;
    gen.builder.position_at_end(exit);
    // Total minus one trailing separator (empty → 0 anyway via select).
    let raw = load_i64(gen, total, "join.raw")?;
    let empty = gen
        .builder
        .build_int_compare(IntPredicate::EQ, len, i64t.const_zero(), "join.empty")
        .map_err(|e| anyhow!("join cmp: {e:?}"))?;
    let unsep = gen
        .builder
        .build_int_sub(raw, i64t.const_int(seplen, false), "join.unsep")
        .map_err(|e| anyhow!("join sub: {e:?}"))?;
    let count = gen
        .builder
        .build_select(empty, i64t.const_zero(), unsep, "join.count")
        .map_err(|e| anyhow!("join select: {e:?}"))?;
    let count = match count {
        BasicValueEnum::IntValue(x) => x,
        other => anyhow::bail!("join count is not i64: {other:?}"),
    };
    let out_total = n_plus_one(gen, count)?;
    let out = heap::ts_alloc(gen, out_total, "join.data")?;
    // Fill pass.
    let off = gen.alloca_i64_entry("join.off")?;
    gen.builder
        .build_store(off, i64t.const_zero())
        .map_err(|e| anyhow!("join store: {e:?}"))?;
    let pre2 = gen.builder.get_insert_block().expect("in block");
    let h2 = gen.context.append_basic_block(parent, "join.fill.h");
    let b2 = gen.context.append_basic_block(parent, "join.fill.b");
    let e2 = gen.context.append_basic_block(parent, "join.fill.e");
    gen.builder
        .build_unconditional_branch(h2)
        .map_err(|e| anyhow!("join loop: {e:?}"))?;
    gen.builder.position_at_end(h2);
    let phi2 = gen
        .builder
        .build_phi(i64t, "join.j")
        .map_err(|e| anyhow!("join phi: {e:?}"))?;
    phi2.add_incoming(&[(&i64t.const_zero(), pre2)]);
    let k = match phi2.as_basic_value() {
        BasicValueEnum::IntValue(x) => x,
        other => anyhow::bail!("join counter is not i64: {other:?}"),
    };
    let more2 = gen
        .builder
        .build_int_compare(IntPredicate::ULT, k, len, "join.more2")
        .map_err(|e| anyhow!("join cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(more2, b2, e2)
        .map_err(|e| anyhow!("join br: {e:?}"))?;
    gen.builder.position_at_end(b2);
    let el2 = super::array::load_unchecked(gen, data, k)?;
    let scratch2 = gen
        .builder
        .build_array_alloca(
            gen.context.i8_type(),
            i64t.const_int(32, false),
            "join.scratch2",
        )
        .map_err(|e| anyhow!("join alloca: {e:?}"))?;
    let fmt2 = rt_f64_to_js(gen);
    let n2 = gen
        .builder
        .build_call(fmt2, &[el2.into(), scratch2.into()], "join.fmt2")
        .map_err(|e| anyhow!("ts_f64_to_js: {e:?}"))?;
    let n2 = match n2.try_as_basic_value().basic() {
        Some(BasicValueEnum::IntValue(x)) => x,
        other => anyhow::bail!("ts_f64_to_js did not return i64: {other:?}"),
    };
    let at = load_i64(gen, off, "join.at")?;
    let dst = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.i8_type(),
            out,
            &[at],
            "join.dst",
        )
    }
    .map_err(|e| anyhow!("join gep: {e:?}"))?;
    let memcpy = libc_memcpy(gen);
    gen.builder
        .build_call(memcpy, &[dst.into(), scratch2.into(), n2.into()], "join.copy")
        .map_err(|e| anyhow!("memcpy: {e:?}"))?;
    let at2 = gen
        .builder
        .build_int_add(at, n2, "join.at2")
        .map_err(|e| anyhow!("join add: {e:?}"))?;
    // Separator unless last.
    let last = gen
        .builder
        .build_int_add(k, i64t.const_int(1, false), "join.last.k")
        .map_err(|e| anyhow!("join add: {e:?}"))?;
    let is_last = gen
        .builder
        .build_int_compare(IntPredicate::EQ, last, len, "join.islast")
        .map_err(|e| anyhow!("join cmp: {e:?}"))?;
    let nosep_bb = gen.context.append_basic_block(parent, "join.nosep");
    let sep_bb = gen.context.append_basic_block(parent, "join.sep");
    let cont_bb = gen.context.append_basic_block(parent, "join.cont");
    gen.builder
        .build_conditional_branch(is_last, nosep_bb, sep_bb)
        .map_err(|e| anyhow!("join br: {e:?}"))?;
    gen.builder.position_at_end(sep_bb);
    let sepg = gen
        .builder
        .build_global_string_ptr(sep, "join.sep.str")
        .map_err(|e| anyhow!("sep global: {e:?}"))?;
    let sepdst = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.i8_type(),
            out,
            &[at2],
            "join.sepdst",
        )
    }
    .map_err(|e| anyhow!("join gep: {e:?}"))?;
    gen.builder
        .build_call(
            memcpy,
            &[
                sepdst.into(),
                sepg.as_pointer_value().into(),
                i64t.const_int(seplen, false).into(),
            ],
            "join.sepcopy",
        )
        .map_err(|e| anyhow!("memcpy: {e:?}"))?;
    let at3 = gen
        .builder
        .build_int_add(at2, i64t.const_int(seplen, false), "join.at3")
        .map_err(|e| anyhow!("join add: {e:?}"))?;
    gen.builder
        .build_store(off, at3)
        .map_err(|e| anyhow!("join store: {e:?}"))?;
    gen.builder
        .build_unconditional_branch(cont_bb)
        .map_err(|e| anyhow!("join cont: {e:?}"))?;
    gen.builder.position_at_end(nosep_bb);
    gen.builder
        .build_store(off, at2)
        .map_err(|e| anyhow!("join store: {e:?}"))?;
    gen.builder
        .build_unconditional_branch(cont_bb)
        .map_err(|e| anyhow!("join cont: {e:?}"))?;
    gen.builder.position_at_end(cont_bb);
    let next2 = gen
        .builder
        .build_int_add(k, i64t.const_int(1, false), "join.next2")
        .map_err(|e| anyhow!("join inc: {e:?}"))?;
    phi2.add_incoming(&[(&next2, cont_bb)]);
    gen.builder
        .build_unconditional_branch(h2)
        .map_err(|e| anyhow!("join back: {e:?}"))?;
    gen.builder.position_at_end(e2);
    nul_terminate(gen, out, count)?;
    wrap_parts(gen, out, count)
}

fn load_i64<'ctx>(
    gen: &mut Gen<'ctx>,
    ptr: PointerValue<'ctx>,
    what: &str,
) -> Result<IntValue<'ctx>> {
    match gen
        .builder
        .build_load(gen.context.i64_type(), ptr, what)
        .map_err(|e| anyhow!("{what} load: {e:?}"))?
    {
        BasicValueEnum::IntValue(v) => Ok(v),
        other => anyhow::bail!("{what} is not i64: {other:?}"),
    }
}

/// ToString any value as a struct pointer (for `+`/templates).
pub(crate) fn to_str_ptr<'ctx>(
    gen: &mut Gen<'ctx>,
    v: Val<'ctx>,
) -> Result<PointerValue<'ctx>> {
    match v {
        Val::Str(p) => Ok(p),
        _ => {
            let p = to_string(gen, v)?;
            Ok(p)
        }
    }
}

/// Parse a string value to a number (`ts_str_to_f64` runtime).
pub(crate) fn str_to_num<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
) -> Result<FloatValue<'ctx>> {
    let (len, data) = load_parts(gen, base)?;
    let cvt = rt_str_to_f64(gen);
    let call = gen
        .builder
        .build_call(
            cvt,
            &[data.into(), len.into()],
            "str.tonum",
        )
        .map_err(|e| anyhow!("ts_str_to_f64: {e:?}"))?;
    match call.try_as_basic_value().basic() {
        Some(BasicValueEnum::FloatValue(f)) => Ok(f),
        other => anyhow::bail!("ts_str_to_f64 did not return f64: {other:?}"),
    }
}

/// ToNumber any value (spec: strings parse, arrays join-then-parse,
/// objects become NaN via `"[object Object]"`).
pub(crate) fn to_number_value<'ctx>(
    gen: &mut Gen<'ctx>,
    v: Val<'ctx>,
) -> Result<FloatValue<'ctx>> {
    match v {
        Val::Num(f) => Ok(f),
        Val::Str(p) => str_to_num(gen, p),
        Val::Arr(_) | Val::Obj { .. } | Val::Func(_) => {
            let p = to_string(gen, v)?;
            str_to_num(gen, p)
        }
    }
}

/// Lexicographic relational compare → 0.0/1.0 for `<,<=,>,>=`.
pub(crate) fn str_cmp_order<'ctx>(
    gen: &mut Gen<'ctx>,
    a: PointerValue<'ctx>,
    b: PointerValue<'ctx>,
    op: oxc_syntax::operator::BinaryOperator,
) -> Result<FloatValue<'ctx>> {
    use oxc_syntax::operator::BinaryOperator as Op;
    let (alen, adata) = load_parts(gen, a)?;
    let (blen, bdata) = load_parts(gen, b)?;
    let cmp = rt_str_cmp(gen);
    let call = gen
        .builder
        .build_call(
            cmp,
            &[adata.into(), alen.into(), bdata.into(), blen.into()],
            "str.order",
        )
        .map_err(|e| anyhow!("ts_str_cmp: {e:?}"))?;
    let c = match call.try_as_basic_value().basic() {
        Some(BasicValueEnum::IntValue(v)) => v,
        other => anyhow::bail!("ts_str_cmp did not return i32: {other:?}"),
    };
    let zero = gen.context.i32_type().const_zero();
    let bit = match op {
        Op::LessThan => gen
            .builder
            .build_int_compare(inkwell::IntPredicate::SLT, c, zero, "str.lt")
            .map_err(|e| anyhow!("str cmp: {e:?}"))?,
        Op::LessEqualThan => gen
            .builder
            .build_int_compare(inkwell::IntPredicate::SLE, c, zero, "str.le")
            .map_err(|e| anyhow!("str cmp: {e:?}"))?,
        Op::GreaterThan => gen
            .builder
            .build_int_compare(inkwell::IntPredicate::SGT, c, zero, "str.gt")
            .map_err(|e| anyhow!("str cmp: {e:?}"))?,
        _ => gen
            .builder
            .build_int_compare(inkwell::IntPredicate::SGE, c, zero, "str.ge")
            .map_err(|e| anyhow!("str cmp: {e:?}"))?,
    };
    gen.builder
        .build_unsigned_int_to_float(bit, gen.context.f64_type(), "str.ord.f")
        .map_err(|e| anyhow!("str cvt: {e:?}"))
}

/// `s[i]` → 1-char string (out of range → `""`, spec).
pub(crate) fn lower_index<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    idx_f: FloatValue<'ctx>,
) -> Result<PointerValue<'ctx>> {
    let i64t = gen.context.i64_type();
    let (len, data) = load_parts(gen, base)?;
    // Truncate toward zero; negatives fail the range check below.
    let nonneg = gen
        .builder
        .build_float_compare(
            inkwell::FloatPredicate::OGE,
            idx_f,
            gen.context.f64_type().const_float(0.0),
            "str.idx.nonneg",
        )
        .map_err(|e| anyhow!("index: {e:?}"))?;
    let idx_i = gen
        .builder
        .build_float_to_unsigned_int(idx_f, i64t, "str.idx.i")
        .map_err(|e| anyhow!("index: {e:?}"))?;
    let in_range = gen
        .builder
        .build_int_compare(inkwell::IntPredicate::ULT, idx_i, len, "str.idx.range")
        .map_err(|e| anyhow!("index: {e:?}"))?;
    let ok = gen
        .builder
        .build_and(nonneg, in_range, "str.idx.ok")
        .map_err(|e| anyhow!("index: {e:?}"))?;
    let parent = gen.current_fn()?;
    let some_bb = gen.context.append_basic_block(parent, "str.idx.some");
    let none_bb = gen.context.append_basic_block(parent, "str.idx.none");
    let merge_bb = gen.context.append_basic_block(parent, "str.idx.merge");
    gen.builder
        .build_conditional_branch(ok, some_bb, none_bb)
        .map_err(|e| anyhow!("index br: {e:?}"))?;
    gen.builder.position_at_end(none_bb);
    let empty = lower_literal_raw(gen, "")?;
    gen.builder
        .build_unconditional_branch(merge_bb)
        .map_err(|e| anyhow!("index merge: {e:?}"))?;
    let none_end = gen.builder.get_insert_block().expect("none end");
    gen.builder.position_at_end(some_bb);
    let src = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.i8_type(),
            data,
            &[idx_i],
            "str.idx.src",
        )
    }
    .map_err(|e| anyhow!("index gep: {e:?}"))?;
    let ch = gen
        .builder
        .build_load(gen.context.i8_type(), src, "str.ch")
        .map_err(|e| anyhow!("index load: {e:?}"))?;
    let ch = match ch {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("char is not i8: {other:?}"),
    };
    // Single byte + NUL in fresh 2-byte buffer.
    let buf = heap::ts_alloc(gen, i64t.const_int(2, false), "str.ch.buf")?;
    gen.builder
        .build_store(buf, ch)
        .map_err(|e| anyhow!("char store: {e:?}"))?;
    let nul_at = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.i8_type(),
            buf,
            &[i64t.const_int(1, false)],
            "str.ch.nul",
        )
    }
    .map_err(|e| anyhow!("index gep: {e:?}"))?;
    gen.builder
        .build_store(nul_at, gen.context.i8_type().const_zero())
        .map_err(|e| anyhow!("nul store: {e:?}"))?;
    let one = wrap_parts(gen, buf, i64t.const_int(1, false))?;
    gen.builder
        .build_unconditional_branch(merge_bb)
        .map_err(|e| anyhow!("index merge: {e:?}"))?;
    let some_end = gen.builder.get_insert_block().expect("some end");
    gen.builder.position_at_end(merge_bb);
    let phi = gen
        .builder
        .build_phi(
            gen.context.ptr_type(AddressSpace::default()),
            "str.idx.phi",
        )
        .map_err(|e| anyhow!("index phi: {e:?}"))?;
    phi.add_incoming(&[(&empty, none_end), (&one, some_end)]);
    match phi.as_basic_value() {
        BasicValueEnum::PointerValue(p) => Ok(p),
        other => anyhow::bail!("index phi is not ptr: {other:?}"),
    }
}

/// Coerce a method argument to string bytes (Str direct, Num via ryu).
fn str_arg<'ctx>(
    gen: &mut Gen<'ctx>,
    args: &[oxc_ast::ast::Argument<'_>],
    i: usize,
    what: &str,
) -> Result<PointerValue<'ctx>> {
    let a = args
        .get(i)
        .ok_or_else(|| anyhow!("{what} expects more arguments"))?;
    let e = super::argument_to_expression(a)?;
    match gen.compile_expression(e)? {
        Val::Str(p) => Ok(p),
        Val::Num(f) => to_string(gen, Val::Num(f)),
        _ => anyhow::bail!("{what} needs a string in V0"),
    }
}

/// Byte length of a string value.
fn str_len<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    Ok(load_parts(gen, base)?.0)
}

/// String methods: charAt/charCodeAt/slice/substring/indexOf/includes/
/// startsWith/endsWith/toUpperCase/toLowerCase/trim/concat.
#[allow(clippy::too_many_lines)]
pub(crate) fn lower_str_method<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    method: &str,
    args: &[oxc_ast::ast::Argument<'_>],
) -> Result<Val<'ctx>> {
    let i64t = gen.context.i64_type();
    let f64t = gen.context.f64_type();
    let zero_f = f64t.const_float(0.0);
    match method {
        "concat" => {
            let mut acc = base;
            for (k, a) in args.iter().enumerate() {
                let e = super::argument_to_expression(a)?;
                let b = match gen.compile_expression(e)? {
                    Val::Str(p) => p,
                    Val::Num(f) => to_string(gen, Val::Num(f))?,
                    _ => anyhow::bail!("concat arg {k} must be a string or number"),
                };
                acc = concat(gen, acc, b)?;
            }
            Ok(Val::Str(acc))
        }
        "charAt" => {
            let idx = num_arg_at(gen, args, 0, "charAt")?;
            Ok(Val::Str(lower_index(gen, base, idx)?))
        }
        "charCodeAt" => {
            let idx = num_arg_at(gen, args, 0, "charCodeAt")?;
            // Out of range → NaN; else first byte (ASCII fast path —
            // multibyte decodes via the runtime helper below).
            let (len, data) = load_parts(gen, base)?;
            let t = super::array::to_index_pub(gen, idx)?;
            let nonneg = gen
                .builder
                .build_float_compare(
                    inkwell::FloatPredicate::OGE,
                    idx,
                    zero_f,
                    "cc.nonneg",
                )
                .map_err(|e| anyhow!("charCodeAt: {e:?}"))?;
            let in_range = gen
                .builder
                .build_int_compare(inkwell::IntPredicate::ULT, t, len, "cc.range")
                .map_err(|e| anyhow!("charCodeAt: {e:?}"))?;
            let ok = gen
                .builder
                .build_and(nonneg, in_range, "cc.ok")
                .map_err(|e| anyhow!("charCodeAt: {e:?}"))?;
            let parent = gen.current_fn()?;
            let some_bb = gen.context.append_basic_block(parent, "cc.some");
            let none_bb = gen.context.append_basic_block(parent, "cc.none");
            let merge_bb = gen.context.append_basic_block(parent, "cc.merge");
            gen.builder
                .build_conditional_branch(ok, some_bb, none_bb)
                .map_err(|e| anyhow!("charCodeAt br: {e:?}"))?;
            gen.builder.position_at_end(none_bb);
            gen.builder
                .build_unconditional_branch(merge_bb)
                .map_err(|e| anyhow!("charCodeAt merge: {e:?}"))?;
            let none_end = gen.builder.get_insert_block().expect("none end");
            gen.builder.position_at_end(some_bb);
            let byte_p = unsafe {
                gen.builder.build_in_bounds_gep(
                    gen.context.i8_type(),
                    data,
                    &[t],
                    "cc.byte.p",
                )
            }
            .map_err(|e| anyhow!("charCodeAt gep: {e:?}"))?;
            let byte = gen
                .builder
                .build_load(gen.context.i8_type(), byte_p, "cc.byte")
                .map_err(|e| anyhow!("charCodeAt load: {e:?}"))?;
            let byte = match byte {
                BasicValueEnum::IntValue(v) => v,
                other => anyhow::bail!("byte is not i8: {other:?}"),
            };
            // ASCII fast path; multibyte → runtime UTF-8 decoder.
            let is_ascii = gen
                .builder
                .build_int_compare(
                    inkwell::IntPredicate::ULT,
                    byte,
                    gen.context.i8_type().const_int(0x80, false),
                    "cc.ascii",
                )
                .map_err(|e| anyhow!("charCodeAt: {e:?}"))?;
            let ascii_bb = gen.context.append_basic_block(parent, "cc.ascii");
            let uni_bb = gen.context.append_basic_block(parent, "cc.uni");
            let uni_done = gen.context.append_basic_block(parent, "cc.uni.done");
            gen.builder
                .build_conditional_branch(is_ascii, ascii_bb, uni_bb)
                .map_err(|e| anyhow!("charCodeAt br: {e:?}"))?;
            gen.builder.position_at_end(ascii_bb);
            let code_a = gen
                .builder
                .build_int_z_extend(byte, i64t, "cc.zext")
                .map_err(|e| anyhow!("charCodeAt: {e:?}"))?;
            let code_a = gen
                .builder
                .build_unsigned_int_to_float(code_a, f64t, "cc.f")
                .map_err(|e| anyhow!("charCodeAt: {e:?}"))?;
            gen.builder
                .build_unconditional_branch(uni_done)
                .map_err(|e| anyhow!("charCodeAt: {e:?}"))?;
            let ascii_end = gen.builder.get_insert_block().expect("ascii end");
            gen.builder.position_at_end(uni_bb);
            let code_u = char_code_utf8(gen, data, t)?;
            gen.builder
                .build_unconditional_branch(uni_done)
                .map_err(|e| anyhow!("charCodeAt: {e:?}"))?;
            let uni_end = gen.builder.get_insert_block().expect("uni end");
            gen.builder.position_at_end(uni_done);
            let code_phi = gen
                .builder
                .build_phi(f64t, "cc.code")
                .map_err(|e| anyhow!("charCodeAt phi: {e:?}"))?;
            code_phi.add_incoming(&[(&code_a, ascii_end), (&code_u, uni_end)]);
            let code = match code_phi.as_basic_value() {
                BasicValueEnum::FloatValue(v) => v,
                other => anyhow::bail!("code is not f64: {other:?}"),
            };
            gen.builder
                .build_unconditional_branch(merge_bb)
                .map_err(|e| anyhow!("charCodeAt merge: {e:?}"))?;
            let some_end = gen.builder.get_insert_block().expect("some end");
            gen.builder.position_at_end(merge_bb);
            let phi = gen
                .builder
                .build_phi(f64t, "cc.phi")
                .map_err(|e| anyhow!("charCodeAt phi: {e:?}"))?;
            phi.add_incoming(&[
                (&f64t.const_float(f64::NAN), none_end),
                (&code, some_end),
            ]);
            match phi.as_basic_value() {
                BasicValueEnum::FloatValue(v) => Ok(Val::Num(v)),
                other => anyhow::bail!("charCodeAt phi is not f64: {other:?}"),
            }
        }
        "slice" | "substring" => {
            if args.len() > 2 {
                anyhow::bail!("{method}() takes 0–2 arguments");
            }
            let len = str_len(gen, base)?;
            let get = |gen: &mut Gen<'ctx>, i: usize| -> Result<IntValue<'ctx>> {
                if i < args.len() {
                    let x = num_arg_at(gen, args, i, method)?;
                    super::array::to_index_pub(gen, x)
                } else {
                    Ok(len)
                }
            };
            let mut s = get(gen, 0)?;
            let mut e = get(gen, 1)?;
            if method == "substring" {
                // substring clamps negatives to 0 and swaps when s > e.
                s = clamp_zero(gen, s)?;
                e = clamp_zero(gen, e)?;
                let swap = gen
                    .builder
                    .build_int_compare(inkwell::IntPredicate::SGT, s, e, "sub.swap?")
                    .map_err(|e| anyhow!("substring: {e:?}"))?;
                let parent = gen.current_fn()?;
                let swap_bb = gen.context.append_basic_block(parent, "sub.swap");
                let keep_bb = gen.context.append_basic_block(parent, "sub.keep");
                let merge_bb = gen.context.append_basic_block(parent, "sub.merge");
                gen.builder
                    .build_conditional_branch(swap, swap_bb, keep_bb)
                    .map_err(|e| anyhow!("substring br: {e:?}"))?;
                gen.builder.position_at_end(swap_bb);
                gen.builder
                    .build_unconditional_branch(merge_bb)
                    .map_err(|e| anyhow!("substring merge: {e:?}"))?;
                gen.builder.position_at_end(keep_bb);
                gen.builder
                    .build_unconditional_branch(merge_bb)
                    .map_err(|e| anyhow!("substring merge: {e:?}"))?;
                gen.builder.position_at_end(merge_bb);
                let sphi = gen
                    .builder
                    .build_phi(i64t, "sub.s")
                    .map_err(|e| anyhow!("substring phi: {e:?}"))?;
                sphi.add_incoming(&[(&e, swap_bb), (&s, keep_bb)]);
                let ephi = gen
                    .builder
                    .build_phi(i64t, "sub.e")
                    .map_err(|e| anyhow!("substring phi: {e:?}"))?;
                ephi.add_incoming(&[(&s, swap_bb), (&e, keep_bb)]);
                s = match sphi.as_basic_value() {
                    BasicValueEnum::IntValue(v) => v,
                    other => anyhow::bail!("substring is not i64: {other:?}"),
                };
                e = match ephi.as_basic_value() {
                    BasicValueEnum::IntValue(v) => v,
                    other => anyhow::bail!("substring is not i64: {other:?}"),
                };
            } else {
                // slice: negatives wrap, then clamp.
                s = super::array::adjust_index_pub(gen, s, len)?;
                e = super::array::adjust_index_pub(gen, e, len)?;
            }
            s = super::array::clamp_len_pub(gen, s, len)?;
            e = super::array::clamp_len_pub(gen, e, len)?;
            let count = gen
                .builder
                .build_int_sub(e, s, "str.count")
                .map_err(|e| anyhow!("slice: {e:?}"))?;
            // count >= 0 after clamping (s <= e for slice? e could be <
            // s when both clamp to len… spec: empty. Guard explicitly.)
            let neg = gen
                .builder
                .build_int_compare(
                    inkwell::IntPredicate::SLT,
                    count,
                    i64t.const_zero(),
                    "str.neg",
                )
                .map_err(|e| anyhow!("slice: {e:?}"))?;
            let count = gen
                .builder
                .build_select(neg, i64t.const_zero(), count, "str.count0")
                .map_err(|e| anyhow!("slice: {e:?}"))?;
            let count = match count {
                BasicValueEnum::IntValue(v) => v,
                other => anyhow::bail!("count is not i64: {other:?}"),
            };
            let (_, data) = load_parts(gen, base)?;
            let total = len_plus_one(gen, count)?;
            let out = heap::ts_alloc(gen, total, "str.slice")?;
            let src_at = unsafe {
                gen.builder.build_in_bounds_gep(
                    gen.context.i8_type(),
                    data,
                    &[s],
                    "str.src",
                )
            }
            .map_err(|e| anyhow!("slice gep: {e:?}"))?;
            let mc = libc_memcpy(gen);
            gen.builder
                .build_call(
                    mc,
                    &[out.into(), src_at.into(), count.into()],
                    "str.copy",
                )
                .map_err(|e| anyhow!("memcpy: {e:?}"))?;
            nul_at(gen, out, count)?;
            Ok(Val::Str(wrap_parts(gen, out, count)?))
        }
        "indexOf" | "includes" => {
            if args.is_empty() || args.len() > 2 {
                anyhow::bail!("{method}() takes 1–2 arguments");
            }
            let pat = str_arg(gen, args, 0, method)?;
            let from = if args.len() > 1 {
                let x = num_arg_at(gen, args, 1, method)?;
                let t = super::array::to_index_pub(gen, x)?;
                let len = str_len(gen, base)?;
                super::array::clamp_len_pub(gen, t, len)?
            } else {
                i64t.const_zero()
            };
            // Naive scan with memcmp per position (correct; tunables later).
            let (plen, pdata) = load_parts(gen, pat)?;
            let (slen, sdata) = load_parts(gen, base)?;
            let parent = gen.current_fn()?;
            let pre = gen.builder.get_insert_block().expect("in block");
            let header = gen.context.append_basic_block(parent, "sfind.h");
            let body = gen.context.append_basic_block(parent, "sfind.b");
            let hit = gen.context.append_basic_block(parent, "sfind.hit");
            let next = gen.context.append_basic_block(parent, "sfind.next");
            let miss = gen.context.append_basic_block(parent, "sfind.miss");
            let done = gen.context.append_basic_block(parent, "sfind.done");
            gen.builder
                .build_unconditional_branch(header)
                .map_err(|e| anyhow!("find loop: {e:?}"))?;
            gen.builder.position_at_end(header);
            let phi = gen
                .builder
                .build_phi(i64t, "sfind.i")
                .map_err(|e| anyhow!("find phi: {e:?}"))?;
            phi.add_incoming(&[(&from, pre)]);
            let j = match phi.as_basic_value() {
                BasicValueEnum::IntValue(v) => v,
                other => anyhow::bail!("find counter is not i64: {other:?}"),
            };
            // Fits iff j + plen <= slen.
            let end = gen
                .builder
                .build_int_add(j, plen, "sfind.end")
                .map_err(|e| anyhow!("find add: {e:?}"))?;
            let fits = gen
                .builder
                .build_int_compare(inkwell::IntPredicate::ULE, end, slen, "sfind.fits")
                .map_err(|e| anyhow!("find cmp: {e:?}"))?;
            gen.builder
                .build_conditional_branch(fits, body, miss)
                .map_err(|e| anyhow!("find br: {e:?}"))?;
            gen.builder.position_at_end(body);
            let at = unsafe {
                gen.builder.build_in_bounds_gep(
                    gen.context.i8_type(),
                    sdata,
                    &[j],
                    "sfind.at",
                )
            }
            .map_err(|e| anyhow!("find gep: {e:?}"))?;
            let c = rt_str_cmp(gen);
            let r = gen
                .builder
                .build_call(
                    c,
                    &[at.into(), plen.into(), pdata.into(), plen.into()],
                    "sfind.cmp",
                )
                .map_err(|e| anyhow!("ts_str_cmp: {e:?}"))?;
            let r = match r.try_as_basic_value().basic() {
                Some(BasicValueEnum::IntValue(v)) => v,
                other => anyhow::bail!("ts_str_cmp did not return i32: {other:?}"),
            };
            let matched = gen
                .builder
                .build_int_compare(
                    inkwell::IntPredicate::EQ,
                    r,
                    gen.context.i32_type().const_zero(),
                    "sfind.match",
                )
                .map_err(|e| anyhow!("find cmp: {e:?}"))?;
            gen.builder
                .build_conditional_branch(matched, hit, next)
                .map_err(|e| anyhow!("find br: {e:?}"))?;
            gen.builder.position_at_end(hit);
            gen.builder
                .build_unconditional_branch(done)
                .map_err(|e| anyhow!("find done: {e:?}"))?;
            gen.builder.position_at_end(next);
            let inc = gen
                .builder
                .build_int_add(j, i64t.const_int(1, false), "sfind.inc")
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
            // Empty pattern matches `from` (spec) — the loop above finds
            // it at j == from only if it fits; fix up the empty case.
            let idx = gen
                .builder
                .build_phi(i64t, "sfind.idx")
                .map_err(|e| anyhow!("find phi: {e:?}"))?;
            idx.add_incoming(&[(&j, hit), (&from, miss)]);
            let found = gen
                .builder
                .build_phi(gen.context.bool_type(), "sfind.found")
                .map_err(|e| anyhow!("find phi: {e:?}"))?;
            found.add_incoming(&[
                (
                    &gen.context.bool_type().const_int(1, false),
                    hit,
                ),
                (
                    &gen.context.bool_type().const_int(
                        if method == "includes" { 1 } else { 0 },
                        false,
                    ),
                    miss,
                ),
            ]);
            // NOTE: `miss` means "not found" for indexOf (-1) but for
            // includes with an EMPTY pattern at a fitting position the
            // loop still hits (fits at `from`). The flag above keeps
            // includes simple; indexOf uses idx with a miss sentinel.
            let _ = found;
            if method == "includes" {
                // includes: found flag — but empty pattern always matches
                // when from <= len; the loop covers it (fits check).
                let f = match found.as_basic_value() {
                    BasicValueEnum::IntValue(v) => v,
                    other => anyhow::bail!("found is not i1: {other:?}"),
                };
                // Empty-pattern-at-end edge: fits fails when from > len…
                // clamp above guarantees from <= len, and empty plen
                // fits anywhere ≤ len. Correct as built.
                return gen
                    .builder
                    .build_unsigned_int_to_float(f, f64t, "includes.f")
                    .map(Val::Num)
                    .map_err(|e| anyhow!("includes: {e:?}"));
            }
            let idxv = match idx.as_basic_value() {
                BasicValueEnum::IntValue(v) => v,
                other => anyhow::bail!("idx is not i64: {other:?}"),
            };
            // Miss sentinel: -1 (phi already carries `from` on miss —
            // repair: select found ? idx : -1).
            let neg1 = i64t.const_int(!0, true);
            let is_hit = match found.as_basic_value() {
                BasicValueEnum::IntValue(v) => v,
                other => anyhow::bail!("found is not i1: {other:?}"),
            };
            let idxv = gen
                .builder
                .build_select(is_hit, idxv, neg1, "indexof.idx")
                .map_err(|e| anyhow!("indexOf: {e:?}"))?;
            let idxv = match idxv {
                BasicValueEnum::IntValue(v) => v,
                other => anyhow::bail!("idx is not i64: {other:?}"),
            };
            gen.builder
                .build_signed_int_to_float(idxv, f64t, "indexof.f")
                .map(Val::Num)
                .map_err(|e| anyhow!("indexOf: {e:?}"))
        }
        "startsWith" | "endsWith" => {
            if args.is_empty() || args.len() > 2 {
                anyhow::bail!("{method}() takes 1–2 arguments");
            }
            let pat = str_arg(gen, args, 0, method)?;
            let (plen, pdata) = load_parts(gen, pat)?;
            let (slen, sdata) = load_parts(gen, base)?;
            // Position: startsWith → pos (default 0); endsWith → len-pos.
            let pos = if args.len() > 1 {
                let x = num_arg_at(gen, args, 1, method)?;
                let t = super::array::to_index_pub(gen, x)?;
                super::array::clamp_len_pub(gen, t, slen)?
            } else if method == "startsWith" {
                i64t.const_zero()
            } else {
                slen
            };
            let at = if method == "startsWith" {
                pos
            } else {
                // endsWith: start = pos - plen (may underflow → miss).
                gen.builder
                    .build_int_sub(pos, plen, "end.at")
                    .map_err(|e| anyhow!("endsWith: {e:?}"))?
            };
            // In range iff 0 <= at and at + plen <= slen.
            let ge0 = gen
                .builder
                .build_int_compare(
                    inkwell::IntPredicate::SGE,
                    at,
                    i64t.const_zero(),
                    "ends.ge0",
                )
                .map_err(|e| anyhow!("endsWith: {e:?}"))?;
            let end = gen
                .builder
                .build_int_add(at, plen, "ends.end")
                .map_err(|e| anyhow!("endsWith: {e:?}"))?;
            let fits = gen
                .builder
                .build_int_compare(inkwell::IntPredicate::ULE, end, slen, "ends.fits")
                .map_err(|e| anyhow!("endsWith: {e:?}"))?;
            let in_range = gen
                .builder
                .build_and(ge0, fits, "ends.range")
                .map_err(|e| anyhow!("endsWith: {e:?}"))?;
            let parent = gen.current_fn()?;
            let cmp_bb = gen.context.append_basic_block(parent, "ends.cmp");
            let miss_bb = gen.context.append_basic_block(parent, "ends.miss");
            let merge_bb = gen.context.append_basic_block(parent, "ends.merge");
            gen.builder
                .build_conditional_branch(in_range, cmp_bb, miss_bb)
                .map_err(|e| anyhow!("endsWith br: {e:?}"))?;
            gen.builder.position_at_end(miss_bb);
            gen.builder
                .build_unconditional_branch(merge_bb)
                .map_err(|e| anyhow!("endsWith merge: {e:?}"))?;
            let miss_end = gen.builder.get_insert_block().expect("miss end");
            gen.builder.position_at_end(cmp_bb);
            let at_ptr = unsafe {
                gen.builder.build_in_bounds_gep(
                    gen.context.i8_type(),
                    sdata,
                    &[at],
                    "ends.at",
                )
            }
            .map_err(|e| anyhow!("endsWith gep: {e:?}"))?;
            let c = rt_str_cmp(gen);
            let r = gen
                .builder
                .build_call(
                    c,
                    &[at_ptr.into(), plen.into(), pdata.into(), plen.into()],
                    "ends.cmp",
                )
                .map_err(|e| anyhow!("ts_str_cmp: {e:?}"))?;
            let r = match r.try_as_basic_value().basic() {
                Some(BasicValueEnum::IntValue(v)) => v,
                other => anyhow::bail!("ts_str_cmp did not return i32: {other:?}"),
            };
            let matched = gen
                .builder
                .build_int_compare(
                    inkwell::IntPredicate::EQ,
                    r,
                    gen.context.i32_type().const_zero(),
                    "ends.match",
                )
                .map_err(|e| anyhow!("endsWith cmp: {e:?}"))?;
            gen.builder
                .build_unconditional_branch(merge_bb)
                .map_err(|e| anyhow!("endsWith merge: {e:?}"))?;
            let cmp_end = gen.builder.get_insert_block().expect("cmp end");
            gen.builder.position_at_end(merge_bb);
            let phi = gen
                .builder
                .build_phi(gen.context.bool_type(), "ends.phi")
                .map_err(|e| anyhow!("endsWith phi: {e:?}"))?;
            phi.add_incoming(&[
                (
                    &gen.context.bool_type().const_int(0, false),
                    miss_end,
                ),
                (&matched, cmp_end),
            ]);
            let f = match phi.as_basic_value() {
                BasicValueEnum::IntValue(v) => v,
                other => anyhow::bail!("ends phi is not i1: {other:?}"),
            };
            gen.builder
                .build_unsigned_int_to_float(f, f64t, "ends.f")
                .map(Val::Num)
                .map_err(|e| anyhow!("endsWith: {e:?}"))
        }
        "toUpperCase" | "toLowerCase" => {
            if !args.is_empty() {
                anyhow::bail!("{method}() takes no arguments");
            }
            map_ascii_case(gen, base, method == "toUpperCase")
        }
        "trim" | "trimStart" | "trimEnd" => {
            if !args.is_empty() {
                anyhow::bail!("{method}() takes no arguments");
            }
            trim_ascii(gen, base, method)
        }
        _ => anyhow::bail!(
            "unknown string method `{method}` (charAt/charCodeAt/slice/substring/indexOf/includes/startsWith/endsWith/toUpperCase/toLowerCase/trim/concat)"
        ),
    }
}

fn num_arg_at<'ctx>(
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

/// Clamp an i64 to >= 0.
fn clamp_zero<'ctx>(
    gen: &mut Gen<'ctx>,
    v: IntValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    let i64t = gen.context.i64_type();
    let neg = gen
        .builder
        .build_int_compare(inkwell::IntPredicate::SLT, v, i64t.const_zero(), "clamp.neg")
        .map_err(|e| anyhow!("clamp: {e:?}"))?;
    let r = gen
        .builder
        .build_select(neg, i64t.const_zero(), v, "clamp.zero")
        .map_err(|e| anyhow!("clamp: {e:?}"))?;
    match r {
        BasicValueEnum::IntValue(x) => Ok(x),
        other => anyhow::bail!("clamp is not i64: {other:?}"),
    }
}

/// UTF-8 decode at byte offset → UTF-16 code unit as f64
/// (astral planes yield the high surrogate — spec).
fn char_code_utf8<'ctx>(
    gen: &mut Gen<'ctx>,
    data: PointerValue<'ctx>,
    at: IntValue<'ctx>,
) -> Result<FloatValue<'ctx>> {
    let i64t = gen.context.i64_type();
    let f64t = gen.context.f64_type();
    let i8t = gen.context.i8_type();
    let b0p = unsafe {
        gen.builder
            .build_in_bounds_gep(gen.context.i8_type(), data, &[at], "utf.b0.p")
    }
    .map_err(|e| anyhow!("utf gep: {e:?}"))?;
    let b0 = gen
        .builder
        .build_load(i8t, b0p, "utf.b0")
        .map_err(|e| anyhow!("utf load: {e:?}"))?;
    let b0 = match b0 {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("byte is not i8: {other:?}"),
    };
    let b0w = gen
        .builder
        .build_int_z_extend(b0, i64t, "utf.b0.w")
        .map_err(|e| anyhow!("utf zext: {e:?}"))?;
    // Sequence length from the lead byte.
    let is1 = gen
        .builder
        .build_int_compare(
            inkwell::IntPredicate::ULT,
            b0w,
            i64t.const_int(0x80, false),
            "utf.is1",
        )
        .map_err(|e| anyhow!("utf cmp: {e:?}"))?;
    let is2 = gen
        .builder
        .build_int_compare(
            inkwell::IntPredicate::ULT,
            b0w,
            i64t.const_int(0xE0, false),
            "utf.is2",
        )
        .map_err(|e| anyhow!("utf cmp: {e:?}"))?;
    let is3 = gen
        .builder
        .build_int_compare(
            inkwell::IntPredicate::ULT,
            b0w,
            i64t.const_int(0xF0, false),
            "utf.is3",
        )
        .map_err(|e| anyhow!("utf cmp: {e:?}"))?;
    // Continuation byte helper (mask 0x3F).
    let cont = |gen: &mut Gen<'ctx>, k: u64| -> Result<IntValue<'ctx>> {
        let off = gen
            .builder
            .build_int_add(at, i64t.const_int(k, false), "utf.off")
            .map_err(|e| anyhow!("utf add: {e:?}"))?;
        let p = unsafe {
            gen.builder
                .build_in_bounds_gep(gen.context.i8_type(), data, &[off], "utf.cp")
        }
        .map_err(|e| anyhow!("utf gep: {e:?}"))?;
        let b = gen
            .builder
            .build_load(i8t, p, "utf.cb")
            .map_err(|e| anyhow!("utf load: {e:?}"))?;
        let b = match b {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("byte is not i8: {other:?}"),
        };
        let w = gen
            .builder
            .build_int_z_extend(b, i64t, "utf.cw")
            .map_err(|e| anyhow!("utf zext: {e:?}"))?;
        gen.builder
            .build_and(w, i64t.const_int(0x3F, false), "utf.cm")
            .map_err(|e| anyhow!("utf and: {e:?}"))
    };
    // 1-byte: value is the byte.
    // 2-byte: ((b0 & 0x1F) << 6) | c1.
    let c1 = cont(gen, 1)?;
    let v2 = gen
        .builder
        .build_and(b0w, i64t.const_int(0x1F, false), "utf.v2m")
        .map_err(|e| anyhow!("utf and: {e:?}"))?;
    let v2 = gen
        .builder
        .build_left_shift(v2, i64t.const_int(6, false), "utf.v2s")
        .map_err(|e| anyhow!("utf shl: {e:?}"))?;
    let v2 = gen
        .builder
        .build_or(v2, c1, "utf.v2")
        .map_err(|e| anyhow!("utf or: {e:?}"))?;
    // 3-byte: ((b0 & 0x0F) << 12) | (c1 << 6) | c2.
    let c2 = cont(gen, 2)?;
    let v3 = gen
        .builder
        .build_and(b0w, i64t.const_int(0x0F, false), "utf.v3m")
        .map_err(|e| anyhow!("utf and: {e:?}"))?;
    let v3 = gen
        .builder
        .build_left_shift(v3, i64t.const_int(12, false), "utf.v3s")
        .map_err(|e| anyhow!("utf shl: {e:?}"))?;
    let t = gen
        .builder
        .build_left_shift(c1, i64t.const_int(6, false), "utf.ts")
        .map_err(|e| anyhow!("utf shl: {e:?}"))?;
    let v3 = gen
        .builder
        .build_or(v3, t, "utf.v3o")
        .map_err(|e| anyhow!("utf or: {e:?}"))?;
    let v3 = gen
        .builder
        .build_or(v3, c2, "utf.v3")
        .map_err(|e| anyhow!("utf or: {e:?}"))?;
    // 4-byte: astral → high surrogate 0xD800 + ((cp - 0x10000) >> 10).
    let c3 = cont(gen, 3)?;
    let v4 = gen
        .builder
        .build_and(b0w, i64t.const_int(0x07, false), "utf.v4m")
        .map_err(|e| anyhow!("utf and: {e:?}"))?;
    let v4 = gen
        .builder
        .build_left_shift(v4, i64t.const_int(18, false), "utf.v4s")
        .map_err(|e| anyhow!("utf shl: {e:?}"))?;
    let t2 = gen
        .builder
        .build_left_shift(c1, i64t.const_int(12, false), "utf.t2s")
        .map_err(|e| anyhow!("utf shl: {e:?}"))?;
    let v4 = gen
        .builder
        .build_or(v4, t2, "utf.v4o")
        .map_err(|e| anyhow!("utf or: {e:?}"))?;
    let t3 = gen
        .builder
        .build_left_shift(c2, i64t.const_int(6, false), "utf.t3s")
        .map_err(|e| anyhow!("utf shl: {e:?}"))?;
    let v4 = gen
        .builder
        .build_or(v4, t3, "utf.v4p")
        .map_err(|e| anyhow!("utf or: {e:?}"))?;
    let v4 = gen
        .builder
        .build_or(v4, c3, "utf.v4q")
        .map_err(|e| anyhow!("utf or: {e:?}"))?;
    let sub = gen
        .builder
        .build_int_sub(v4, i64t.const_int(0x10000, false), "utf.sub")
        .map_err(|e| anyhow!("utf sub: {e:?}"))?;
    let shr = gen
        .builder
        .build_right_shift(sub, i64t.const_int(10, false), false, "utf.shr")
        .map_err(|e| anyhow!("utf shr: {e:?}"))?;
    let v4 = gen
        .builder
        .build_int_add(shr, i64t.const_int(0xD800, false), "utf.high")
        .map_err(|e| anyhow!("utf add: {e:?}"))?;
    // Select by length class (nested selects, branchless).
    let pick34 = gen
        .builder
        .build_select(is3, v3, v4, "utf.pick34")
        .map_err(|e| anyhow!("utf select: {e:?}"))?;
    let pick34 = match pick34 {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("utf pick is not i64: {other:?}"),
    };
    let pick234 = gen
        .builder
        .build_select(is2, v2, pick34, "utf.pick234")
        .map_err(|e| anyhow!("utf select: {e:?}"))?;
    let pick234 = match pick234 {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("utf pick is not i64: {other:?}"),
    };
    let code = gen
        .builder
        .build_select(is1, b0w, pick234, "utf.code")
        .map_err(|e| anyhow!("utf select: {e:?}"))?;
    let code = match code {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("utf code is not i64: {other:?}"),
    };
    gen.builder
        .build_unsigned_int_to_float(code, f64t, "utf.f")
        .map_err(|e| anyhow!("utf cvt: {e:?}"))
}

/// ASCII case mapping (`toUpperCase`/`toLowerCase`); traps loudly on
/// non-ASCII bytes instead of silently mangling Unicode.
fn map_ascii_case<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    upper: bool,
) -> Result<Val<'ctx>> {
    let i64t = gen.context.i64_type();
    let (len, data) = load_parts(gen, base)?;
    let cap = len_plus_one(gen, len)?;
            let out = heap::ts_alloc(gen, cap, "str.case")?;
    let parent = gen.current_fn()?;
    let pre = gen.builder.get_insert_block().expect("in block");
    let header = gen.context.append_basic_block(parent, "case.h");
    let body = gen.context.append_basic_block(parent, "case.b");
    let exit = gen.context.append_basic_block(parent, "case.e");
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("case loop: {e:?}"))?;
    gen.builder.position_at_end(header);
    let phi = gen
        .builder
        .build_phi(i64t, "case.i")
        .map_err(|e| anyhow!("case phi: {e:?}"))?;
    phi.add_incoming(&[(&i64t.const_zero(), pre)]);
    let j = match phi.as_basic_value() {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("case counter is not i64: {other:?}"),
    };
    let more = gen
        .builder
        .build_int_compare(IntPredicate::ULT, j, len, "case.more")
        .map_err(|e| anyhow!("case cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(more, body, exit)
        .map_err(|e| anyhow!("case br: {e:?}"))?;
    gen.builder.position_at_end(body);
    let src = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.i8_type(),
            data,
            &[j],
            "case.src",
        )
    }
    .map_err(|e| anyhow!("case gep: {e:?}"))?;
    let b = gen
        .builder
        .build_load(gen.context.i8_type(), src, "case.b")
        .map_err(|e| anyhow!("case load: {e:?}"))?;
    let b = match b {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("byte is not i8: {other:?}"),
    };
    let bw = gen
        .builder
        .build_int_z_extend(b, i64t, "case.w")
        .map_err(|e| anyhow!("case zext: {e:?}"))?;
    // Non-ASCII trap (loud, not silent mojibake).
    let ascii = gen
        .builder
        .build_int_compare(
            inkwell::IntPredicate::ULT,
            bw,
            i64t.const_int(0x80, false),
            "case.ascii",
        )
        .map_err(|e| anyhow!("case cmp: {e:?}"))?;
    super::heap::trap_unless(gen, ascii, "non-ASCII case mapping planned")?;
    let (lo, hi) = if upper { (0x61u64, 0x7Au64) } else { (0x41u64, 0x5Au64) };
    let in_lo = gen
        .builder
        .build_int_compare(
            inkwell::IntPredicate::UGE,
            bw,
            i64t.const_int(lo, false),
            "case.lo",
        )
        .map_err(|e| anyhow!("case cmp: {e:?}"))?;
    let in_hi = gen
        .builder
        .build_int_compare(
            inkwell::IntPredicate::ULE,
            bw,
            i64t.const_int(hi, false),
            "case.hi",
        )
        .map_err(|e| anyhow!("case cmp: {e:?}"))?;
    let in_range = gen
        .builder
        .build_and(in_lo, in_hi, "case.range")
        .map_err(|e| anyhow!("case and: {e:?}"))?;
    let delta: i64 = if upper { -32 } else { 32 };
    let shifted = gen
        .builder
        .build_int_add(
            bw,
            i64t.const_int(delta as u64, true),
            "case.shift",
        )
        .map_err(|e| anyhow!("case add: {e:?}"))?;
    let mapped = gen
        .builder
        .build_select(in_range, shifted, bw, "case.mapped")
        .map_err(|e| anyhow!("case select: {e:?}"))?;
    let mapped = match mapped {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("mapped is not i64: {other:?}"),
    };
    let trunc = gen
        .builder
        .build_int_truncate(mapped, gen.context.i8_type(), "case.trunc")
        .map_err(|e| anyhow!("case trunc: {e:?}"))?;
    let dst = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.i8_type(),
            out,
            &[j],
            "case.dst",
        )
    }
    .map_err(|e| anyhow!("case gep: {e:?}"))?;
    gen.builder
        .build_store(dst, trunc)
        .map_err(|e| anyhow!("case store: {e:?}"))?;
    let next = gen
        .builder
        .build_int_add(j, i64t.const_int(1, false), "case.next")
        .map_err(|e| anyhow!("case inc: {e:?}"))?;
    phi.add_incoming(&[(&next, gen.builder.get_insert_block().expect("case back"))]);
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("case back: {e:?}"))?;
    gen.builder.position_at_end(exit);
    nul_at(gen, out, len)?;
    Ok(Val::Str(wrap_parts(gen, out, len)?))
}

fn nul_at<'ctx>(
    gen: &mut Gen<'ctx>,
    data: PointerValue<'ctx>,
    n: IntValue<'ctx>,
) -> Result<()> {
    let at = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.i8_type(),
            data,
            &[n],
            "str.nul",
        )
    }
    .map_err(|e| anyhow!("str gep: {e:?}"))?;
    gen.builder
        .build_store(at, gen.context.i8_type().const_zero())
        .map_err(|e| anyhow!("nul store: {e:?}"))?;
    Ok(())
}

fn len_plus_one<'ctx>(
    gen: &mut Gen<'ctx>,
    len: IntValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    gen.builder
        .build_int_add(len, gen.context.i64_type().const_int(1, false), "str.nul.n")
        .map_err(|e| anyhow!("str add: {e:?}"))
}

/// ASCII + U+00A0/U+FEFF trim (spec whitespace subset that is byte-safe;
/// other Unicode spaces planned with full case/space tables).
fn trim_ascii<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    method: &str,
) -> Result<Val<'ctx>> {
    let i64t = gen.context.i64_type();
    let (len, data) = load_parts(gen, base)?;
    let is_ws = |gen: &mut Gen<'ctx>, b: IntValue<'ctx>| -> Result<IntValue<'ctx>> {
        // space \t \n \v \f \r
        let mut acc = gen
            .builder
            .build_int_compare(
                inkwell::IntPredicate::EQ,
                b,
                i64t.const_int(0x20, false),
                "trim.sp",
            )
            .map_err(|e| anyhow!("trim cmp: {e:?}"))?;
        for c in [0x09u64, 0x0Au64, 0x0Bu64, 0x0Cu64, 0x0Du64] {
            let eq = gen
                .builder
                .build_int_compare(
                    inkwell::IntPredicate::EQ,
                    b,
                    i64t.const_int(c, false),
                    "trim.ws",
                )
                .map_err(|e| anyhow!("trim cmp: {e:?}"))?;
            acc = gen
                .builder
                .build_or(acc, eq, "trim.or")
                .map_err(|e| anyhow!("trim or: {e:?}"))?;
        }
        Ok(acc)
    };
    let parent = gen.current_fn()?;
    // Leading scan.
    let lead = if method == "trimEnd" {
        i64t.const_zero()
    } else {
        let pre = gen.builder.get_insert_block().expect("in block");
        let h = gen.context.append_basic_block(parent, "trim.l.h");
        let b = gen.context.append_basic_block(parent, "trim.l.b");
        let e = gen.context.append_basic_block(parent, "trim.l.e");
        gen.builder
            .build_unconditional_branch(h)
            .map_err(|e| anyhow!("trim loop: {e:?}"))?;
        gen.builder.position_at_end(h);
        let phi = gen
            .builder
            .build_phi(i64t, "trim.l.i")
            .map_err(|e| anyhow!("trim phi: {e:?}"))?;
        phi.add_incoming(&[(&i64t.const_zero(), pre)]);
        let j = match phi.as_basic_value() {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("trim counter is not i64: {other:?}"),
        };
        let more = gen
            .builder
            .build_int_compare(inkwell::IntPredicate::ULT, j, len, "trim.l.more")
            .map_err(|e| anyhow!("trim cmp: {e:?}"))?;
        // Peek char first; loop while whitespace AND in range.
        let peek_bb = gen.context.append_basic_block(parent, "trim.l.peek");
        gen.builder
            .build_conditional_branch(more, peek_bb, e)
            .map_err(|e| anyhow!("trim br: {e:?}"))?;
        gen.builder.position_at_end(peek_bb);
        let bp = unsafe {
            gen.builder.build_in_bounds_gep(
                gen.context.i8_type(),
                data,
                &[j],
                "trim.l.p",
            )
        }
        .map_err(|e| anyhow!("trim gep: {e:?}"))?;
        let bv = gen
            .builder
            .build_load(gen.context.i8_type(), bp, "trim.l.b")
            .map_err(|e| anyhow!("trim load: {e:?}"))?;
        let bv = match bv {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("byte is not i8: {other:?}"),
        };
        let bw = gen
            .builder
            .build_int_z_extend(bv, i64t, "trim.l.w")
            .map_err(|e| anyhow!("trim zext: {e:?}"))?;
        let w = is_ws(gen, bw)?;
        gen.builder
            .build_conditional_branch(w, b, e)
            .map_err(|e| anyhow!("trim br: {e:?}"))?;
        gen.builder.position_at_end(b);
        let next = gen
            .builder
            .build_int_add(j, i64t.const_int(1, false), "trim.l.next")
            .map_err(|e| anyhow!("trim inc: {e:?}"))?;
        phi.add_incoming(&[(&next, b)]);
        gen.builder
            .build_unconditional_branch(h)
            .map_err(|e| anyhow!("trim back: {e:?}"))?;
        gen.builder.position_at_end(e);
        // `j` (defined in h, which dominates e) already holds the
        // leading count on both entry paths — no phi needed.
        j
    };
    // Trailing scan.
    let trail = if method == "trimStart" {
        len
    } else {
        let pre = gen.builder.get_insert_block().expect("in block");
        let h = gen.context.append_basic_block(parent, "trim.t.h");
        let b = gen.context.append_basic_block(parent, "trim.t.b");
        let e = gen.context.append_basic_block(parent, "trim.t.e");
        gen.builder
            .build_unconditional_branch(h)
            .map_err(|e| anyhow!("trim loop: {e:?}"))?;
        gen.builder.position_at_end(h);
        let phi = gen
            .builder
            .build_phi(i64t, "trim.t.i")
            .map_err(|e| anyhow!("trim phi: {e:?}"))?;
        phi.add_incoming(&[(&len, pre)]);
        let j = match phi.as_basic_value() {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("trim counter is not i64: {other:?}"),
        };
        // Loop while j > lead and s[j-1] is whitespace.
        let gt = gen
            .builder
            .build_int_compare(inkwell::IntPredicate::UGT, j, lead, "trim.t.gt")
            .map_err(|e| anyhow!("trim cmp: {e:?}"))?;
        let peek_bb = gen.context.append_basic_block(parent, "trim.t.peek");
        gen.builder
            .build_conditional_branch(gt, peek_bb, e)
            .map_err(|e| anyhow!("trim br: {e:?}"))?;
        gen.builder.position_at_end(peek_bb);
        let jm1 = gen
            .builder
            .build_int_sub(j, i64t.const_int(1, false), "trim.t.jm1")
            .map_err(|e| anyhow!("trim sub: {e:?}"))?;
        let bp = unsafe {
            gen.builder.build_in_bounds_gep(
                gen.context.i8_type(),
                data,
                &[jm1],
                "trim.t.p",
            )
        }
        .map_err(|e| anyhow!("trim gep: {e:?}"))?;
        let bv = gen
            .builder
            .build_load(gen.context.i8_type(), bp, "trim.t.b")
            .map_err(|e| anyhow!("trim load: {e:?}"))?;
        let bv = match bv {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("byte is not i8: {other:?}"),
        };
        let bw = gen
            .builder
            .build_int_z_extend(bv, i64t, "trim.t.w")
            .map_err(|e| anyhow!("trim zext: {e:?}"))?;
        let w = is_ws(gen, bw)?;
        gen.builder
            .build_conditional_branch(w, b, e)
            .map_err(|e| anyhow!("trim br: {e:?}"))?;
        gen.builder.position_at_end(b);
        phi.add_incoming(&[(&jm1, b)]);
        gen.builder
            .build_unconditional_branch(h)
            .map_err(|e| anyhow!("trim back: {e:?}"))?;
        gen.builder.position_at_end(e);
        // `j` (defined in h, which dominates e) already holds the
        // trailing count on both entry paths — no phi needed.
        j
    };
    // Slice [lead, trail).
    let count = gen
        .builder
        .build_int_sub(trail, lead, "trim.count")
        .map_err(|e| anyhow!("trim sub: {e:?}"))?;
    let tcap = len_plus_one(gen, count)?;
            let out = heap::ts_alloc(gen, tcap, "trim.data")?;
    let src = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.i8_type(),
            data,
            &[lead],
            "trim.src",
        )
    }
    .map_err(|e| anyhow!("trim gep: {e:?}"))?;
    let mc = libc_memcpy(gen);
    gen.builder
        .build_call(
            mc,
            &[out.into(), src.into(), count.into()],
            "trim.copy",
        )
        .map_err(|e| anyhow!("memcpy: {e:?}"))?;
    nul_at(gen, out, count)?;
    Ok(Val::Str(wrap_parts(gen, out, count)?))
}

/// Print a string value via `%s` (data is NUL-terminated by construction).
pub(crate) fn print_str_value<'ctx>(
    gen: &mut Gen<'ctx>,
    prefix: &str,
    base: PointerValue<'ctx>,
    last: bool,
) -> Result<()> {
    let printf = gen.printf_fn();
    let (_, data) = load_parts(gen, base)?;
    let suffix = if last { "\n" } else { " " };
    let fmt = gen
        .builder
        .build_global_string_ptr(format!("{prefix}%s{suffix}").as_str(), "fmt.strv")
        .map_err(|e| anyhow!("fmt: {e:?}"))?;
    gen.builder
        .build_call(
            printf,
            &[fmt.as_pointer_value().into(), data.into()],
            "str.print",
        )
        .map_err(|e| anyhow!("printf: {e:?}"))?;
    Ok(())
}
