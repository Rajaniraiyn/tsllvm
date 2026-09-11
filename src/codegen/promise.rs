//! Promises + microtask queue: phase-1 async without an event loop.
//!
//! Model (Rust-futures-inspired, not V8): `async` functions run eagerly
//! and return *resolved* promise objects; `await` extracts the value.
//! Nothing suspends because nothing can pend yet (no async IO) — but
//! ORDERING is already spec-correct: `.then` callbacks always run as
//! microtasks, so `p.then(cb); log(1)` prints `1` first.
//!
//! Representation: heap struct `{ state, value, cbfn, onr, child,
//! handled }` (all doubles; pointers/fn-addrs as exact bit patterns —
//! 48-bit addresses fit the 53-bit mantissa). States: 0 pending,
//! 1 resolved, 2 rejected.
//!
//! Microtasks: seven parallel globals (`kind/fn/arg/aux/arity/env` × 4096)
//! plus head/tail indices. Kinds: DIRECT (call fn(arg)), THEN (resolve
//! child with callback result), FINALLY_OK / FINALLY_REJ. Drained at
//! `await` points and end of `main`. Callbacks are named functions,
//! arrows, or closure bindings taking 0–1 numbers (env flows alongside).

use anyhow::{anyhow, Result};
use inkwell::types::StructType;
use inkwell::values::{BasicValue, BasicValueEnum, FloatValue, FunctionValue, IntValue, PointerValue};
use inkwell::{AddressSpace, FloatPredicate, IntPredicate};
use oxc_ast::ast::Argument;

use super::heap;
use super::{expect_num, Gen, Val, ValKind};

pub(crate) const PROMISE: &str = "Promise";

/// Field indices into the promise struct.
const F_STATE: u32 = 0;
const F_VALUE: u32 = 1;
const F_CBFN: u32 = 2;
const F_ONR: u32 = 3;
const F_CHILD: u32 = 4;
const F_HANDLED: u32 = 5;

/// Queue entry kinds.
const Q_DIRECT: u64 = 0;
const Q_THEN: u64 = 1;
const Q_FINALLY_OK: u64 = 2;
const Q_FINALLY_REJ: u64 = 3;

const MT_CAP: u64 = 4096;

/// Lazily register the Promise shape; returns its id.
pub(crate) fn ensure_shape(gen: &mut Gen<'_>) -> u32 {
    if let Some(id) = gen.promise_shape {
        return id;
    }
    let id = gen.shapes.len() as u32;
    let mk = |name: &str| super::shape::Field {
        name: name.to_string(),
        kind: ValKind::Num,
        shape: None,
    };
    gen.shapes.push(super::shape::Shape {
        fields: vec![
            mk("state"),
            mk("value"),
            mk("cbfn"),
            mk("onr"),
            mk("child"),
            mk("handled"),
        ],
        class: Some(PROMISE.to_string()),
    });
    gen.promise_shape = Some(id);
    gen.prune_notes.push("linked synthetic class Promise".to_string());
    id
}

fn struct_ty<'ctx>(gen: &Gen<'ctx>) -> StructType<'ctx> {
    let shape_id = gen.promise_shape.expect("promise shape registered");
    gen.shapes[shape_id as usize].llvm_ty(gen)
}

fn field<'ctx>(
    gen: &Gen<'ctx>,
    ty: StructType<'ctx>,
    base: PointerValue<'ctx>,
    idx: u32,
    what: &str,
) -> Result<PointerValue<'ctx>> {
    gen.builder
        .build_struct_gep(ty, base, idx, what)
        .map_err(|e| anyhow!("{what} gep: {e:?}"))
}

fn load_f64<'ctx>(gen: &mut Gen<'ctx>, ptr: PointerValue<'ctx>, what: &str) -> Result<FloatValue<'ctx>> {
    let v = gen
        .builder
        .build_load(gen.context.f64_type(), ptr, what)
        .map_err(|e| anyhow!("{what} load: {e:?}"))?;
    match v {
        BasicValueEnum::FloatValue(f) => Ok(f),
        other => anyhow::bail!("{what} is not f64: {other:?}"),
    }
}

fn load_i64<'ctx>(gen: &mut Gen<'ctx>, ptr: PointerValue<'ctx>, what: &str) -> Result<IntValue<'ctx>> {
    let v = gen
        .builder
        .build_load(gen.context.i64_type(), ptr, what)
        .map_err(|e| anyhow!("{what} load: {e:?}"))?;
    match v {
        BasicValueEnum::IntValue(x) => Ok(x),
        other => anyhow::bail!("{what} is not i64: {other:?}"),
    }
}

/// f64 ↔ i64 exact bitcast (pointer/fn-addr smuggling through Num slots).
fn to_bits<'ctx>(gen: &mut Gen<'ctx>, v: IntValue<'ctx>) -> Result<FloatValue<'ctx>> {
    match gen
        .builder
        .build_bit_cast(v, gen.context.f64_type(), "bits")
        .map_err(|e| anyhow!("bitcast: {e:?}"))?
    {
        BasicValueEnum::FloatValue(f) => Ok(f),
        other => anyhow::bail!("bitcast is not f64: {other:?}"),
    }
}

fn from_bits<'ctx>(gen: &mut Gen<'ctx>, v: FloatValue<'ctx>) -> Result<IntValue<'ctx>> {
    match gen
        .builder
        .build_bit_cast(v, gen.context.i64_type(), "unbits")
        .map_err(|e| anyhow!("bitcast: {e:?}"))?
    {
        BasicValueEnum::IntValue(x) => Ok(x),
        other => anyhow::bail!("bitcast is not i64: {other:?}"),
    }
}

fn ptr_to_bits<'ctx>(gen: &mut Gen<'ctx>, p: PointerValue<'ctx>) -> Result<FloatValue<'ctx>> {
    let i = gen
        .builder
        .build_ptr_to_int(p, gen.context.i64_type(), "ptr.bits")
        .map_err(|e| anyhow!("ptrtoint: {e:?}"))?;
    to_bits(gen, i)
}

fn bits_to_ptr<'ctx>(
    gen: &mut Gen<'ctx>,
    v: FloatValue<'ctx>,
) -> Result<PointerValue<'ctx>> {
    let i = from_bits(gen, v)?;
    Ok(gen
        .builder
        .build_int_to_ptr(
            i,
            gen.context.ptr_type(AddressSpace::default()),
            "bits.ptr",
        )
        .map_err(|e| anyhow!("inttoptr: {e:?}"))?)
}

/// Allocate a promise with the given state/value.
fn alloc_promise<'ctx>(
    gen: &mut Gen<'ctx>,
    state: f64,
    value: FloatValue<'ctx>,
) -> Result<PointerValue<'ctx>> {
    ensure_shape(gen);
    let sty = struct_ty(gen);
    let base = heap::ts_alloc(gen, sty.size_of().expect("sized"), "promise")?;
    let zero = gen.context.f64_type().const_float(0.0);
    let st = gen.context.f64_type().const_float(state);
    for (i, v) in [st, value, zero, zero, zero, zero].iter().enumerate() {
        let fp = field(gen, sty, base, i as u32, "promise.init")?;
        gen.builder
            .build_store(fp, *v)
            .map_err(|e| anyhow!("promise init: {e:?}"))?;
    }
    Ok(base)
}

/// A resolved promise holding `value`.
pub(crate) fn new_resolved<'ctx>(
    gen: &mut Gen<'ctx>,
    value: FloatValue<'ctx>,
) -> Result<Val<'ctx>> {
    let shape = ensure_shape(gen);
    Ok(Val::Obj {
        ptr: alloc_promise(gen, 1.0, value)?,
        shape,
    })
}

/// A rejected promise holding `reason` (loud unless later caught).
pub(crate) fn new_rejected<'ctx>(
    gen: &mut Gen<'ctx>,
    reason: FloatValue<'ctx>,
) -> Result<Val<'ctx>> {
    let shape = ensure_shape(gen);
    let ptr = alloc_promise(gen, 2.0, reason)?;
    bump_unhandled(gen, 1)?;
    Ok(Val::Obj { ptr, shape })
}

/// Global unhandled-rejection counter (`__ts_unhandled`, zero-init).
fn unhandled_global<'ctx>(gen: &mut Gen<'ctx>) -> PointerValue<'ctx> {
    if let Some(g) = gen.module.get_global("__ts_unhandled") {
        return g.as_pointer_value();
    }
    let i64t = gen.context.i64_type();
    let g = gen.module.add_global(i64t, None, "__ts_unhandled");
    g.set_initializer(&i64t.const_zero());
    g.as_pointer_value()
}

pub(crate) fn bump_unhandled(gen: &mut Gen<'_>, delta: i64) -> Result<()> {    let g = unhandled_global(gen);
    let i64t = gen.context.i64_type();
    let cur = load_i64(gen, g, "unhandled")?;
    let next = if delta >= 0 {
        gen.builder
            .build_int_add(cur, i64t.const_int(delta as u64, false), "unhandled.inc")
            .map_err(|e| anyhow!("unhandled: {e:?}"))?
    } else {
        gen.builder
            .build_int_sub(cur, i64t.const_int((-delta) as u64, false), "unhandled.dec")
            .map_err(|e| anyhow!("unhandled: {e:?}"))?
    };
    gen.builder
        .build_store(g, next)
        .map_err(|e| anyhow!("unhandled store: {e:?}"))?;
    Ok(())
}

/// Check for unhandled rejections at the end of `main` (loud trap).
pub(crate) fn check_unhandled(gen: &mut Gen<'_>) -> Result<()> {
    let g = unhandled_global(gen);
    let i64t = gen.context.i64_type();
    let cur = load_i64(gen, g, "unhandled")?;
    let bad = gen
        .builder
        .build_int_compare(IntPredicate::NE, cur, i64t.const_zero(), "unhandled.bad")
        .map_err(|e| anyhow!("unhandled cmp: {e:?}"))?;
    let parent = gen.current_fn()?;
    let trap_bb = gen.context.append_basic_block(parent, "unhandled.trap");
    let ok_bb = gen.context.append_basic_block(parent, "unhandled.ok");
    gen.builder
        .build_conditional_branch(bad, trap_bb, ok_bb)
        .map_err(|e| anyhow!("unhandled br: {e:?}"))?;
    gen.builder.position_at_end(trap_bb);
    let printf = gen.printf_fn();
    let fmt = gen
        .builder
        .build_global_string_ptr("unhandled promise rejection\n", "fmt.unhandled")
        .map_err(|e| anyhow!("fmt: {e:?}"))?;
    gen.builder
        .build_call(printf, &[fmt.as_pointer_value().into()], "unhandled.print")
        .map_err(|e| anyhow!("printf: {e:?}"))?;
    heap::trap_now(gen)?;
    gen.builder.position_at_end(ok_bb);
    Ok(())
}

// ---------------------------------------------------------------------------
// Microtask queue: parallel globals + drain function.
// ---------------------------------------------------------------------------

/// Lazily get (or create, zero-initialized) a module global array slot.
fn queue_global<'ctx>(
    gen: &mut Gen<'ctx>,
    name: &str,
    is_float: bool,
) -> PointerValue<'ctx> {
    if let Some(g) = gen.module.get_global(name) {
        return g.as_pointer_value();
    }
    let g = if is_float {
        let ty = gen.context.f64_type().array_type(MT_CAP as u32);
        let g = gen.module.add_global(ty, None, name);
        g.set_initializer(&ty.const_zero());
        g
    } else {
        let ty = gen.context.i64_type().array_type(MT_CAP as u32);
        let g = gen.module.add_global(ty, None, name);
        // Zero initializer for the whole array.
        g.set_initializer(&ty.const_zero());
        g
    };
    g.as_pointer_value()
}

fn queue_scalar<'ctx>(gen: &mut Gen<'ctx>, name: &str) -> PointerValue<'ctx> {
    if let Some(g) = gen.module.get_global(name) {
        return g.as_pointer_value();
    }
    let i64t = gen.context.i64_type();
    let g = gen.module.add_global(i64t, None, name);
    g.set_initializer(&i64t.const_zero());
    g.as_pointer_value()
}

/// Enqueue a microtask. `fn_addr` 0 with kind THEN = passthrough.
/// `env` carries the closure environment (0 = null) for captures.
pub(crate) fn enqueue<'ctx>(
    gen: &mut Gen<'ctx>,
    kind: u64,
    fn_addr: IntValue<'ctx>,
    arg: FloatValue<'ctx>,
    aux: IntValue<'ctx>,
    arity: u64,
    env: IntValue<'ctx>,
) -> Result<()> {
    let i64t = gen.context.i64_type();
    let f64t = gen.context.f64_type();
    let kinds = queue_global(gen, "__ts_mt_kind", false);
    let fns = queue_global(gen, "__ts_mt_fn", false);
    let args = queue_global(gen, "__ts_mt_arg", true);
    let auxs = queue_global(gen, "__ts_mt_aux", false);
    let tails = queue_scalar(gen, "__ts_mt_tail");
    let tail = load_i64(gen, tails, "mt.tail")?;
    // Capacity trap (loud, not silent drop).
    let full = gen
        .builder
        .build_int_compare(
            IntPredicate::UGE,
            tail,
            i64t.const_int(MT_CAP, false),
            "mt.full",
        )
        .map_err(|e| anyhow!("queue cmp: {e:?}"))?;
    let ok = gen
        .builder
        .build_not(full, "mt.ok")
        .map_err(|e| anyhow!("queue not: {e:?}"))?;
    heap::trap_unless(gen, ok, "microtask queue overflow (4096)")?;
    // Reload tail past the check blocks (SSA dominance).
    let tail = load_i64(gen, tails, "mt.tail2")?;
    gen.builder
        .build_store(
            queue_slot(gen, kinds, false, tail, "mt.kind.p")?,
            i64t.const_int(kind, false),
        )
        .map_err(|e| anyhow!("queue store: {e:?}"))?;
    gen.builder
        .build_store(queue_slot(gen, fns, false, tail, "mt.fn.p")?, fn_addr)
        .map_err(|e| anyhow!("queue store: {e:?}"))?;
    gen.builder
        .build_store(queue_slot(gen, args, true, tail, "mt.arg.p")?, arg)
        .map_err(|e| anyhow!("queue store: {e:?}"))?;
    gen.builder
        .build_store(queue_slot(gen, auxs, false, tail, "mt.aux.p")?, aux)
        .map_err(|e| anyhow!("queue store: {e:?}"))?;
    let arities = queue_global(gen, "__ts_mt_arity", false);
    gen.builder
        .build_store(
            queue_slot(gen, arities, false, tail, "mt.arity.p")?,
            i64t.const_int(arity, false),
        )
        .map_err(|e| anyhow!("queue store: {e:?}"))?;
    let envs = queue_global(gen, "__ts_mt_env", false);
    gen.builder
        .build_store(queue_slot(gen, envs, false, tail, "mt.env.p")?, env)
        .map_err(|e| anyhow!("queue store: {e:?}"))?;
    let next = gen
        .builder
        .build_int_add(tail, i64t.const_int(1, false), "mt.next")
        .map_err(|e| anyhow!("queue inc: {e:?}"))?;
    gen.builder
        .build_store(tails, next)
        .map_err(|e| anyhow!("queue store: {e:?}"))?;
    Ok(())
}

/// GEP into a queue parallel array at `tail`.
fn queue_slot<'ctx>(
    gen: &Gen<'ctx>,
    arr: PointerValue<'ctx>,
    is_float: bool,
    tail: IntValue<'ctx>,
    what: &str,
) -> Result<PointerValue<'ctx>> {
    let ty: inkwell::types::BasicTypeEnum<'ctx> = if is_float {
        gen.context.f64_type().into()
    } else {
        gen.context.i64_type().into()
    };
    unsafe { gen.builder.build_in_bounds_gep(ty, arr, &[tail], what) }
        .map_err(|e| anyhow!("{what} gep: {e:?}"))
}

/// Emit (once) and call the drain function: runs queued microtasks
/// FIFO, including ones enqueued during the drain (spec order).
pub(crate) fn drain_microtasks(gen: &mut Gen<'_>) -> Result<()> {
    let fv = if let Some(f) = gen.module.get_function("__ts_drain") {
        f
    } else {
        let void = gen.context.void_type();
        let fv = gen
            .module
            .add_function("__ts_drain", void.fn_type(&[], false), None);
        gen.mark_nounwind(fv);
        build_drain_body(gen, fv)?;
        fv
    };
    gen.builder
        .build_call(fv, &[], "drain")
        .map_err(|e| anyhow!("drain call: {e:?}"))?;
    Ok(())
}

fn build_drain_body<'ctx>(
    gen: &mut Gen<'ctx>,
    fv: inkwell::values::FunctionValue<'ctx>,
) -> Result<()> {
    // Shapes may not exist yet (drain before any promise) — register now.
    ensure_shape(gen);
    let i64t = gen.context.i64_type();
    let f64t = gen.context.f64_type();
    let entry = gen.context.append_basic_block(fv, "entry");
    let header = gen.context.append_basic_block(fv, "drain.header");
    let body = gen.context.append_basic_block(fv, "drain.body");
    let exit = gen.context.append_basic_block(fv, "drain.exit");
    let caller = gen.builder.get_insert_block();
    gen.builder.position_at_end(entry);
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("drain entry: {e:?}"))?;

    // Head/tail live in globals (reloaded every check — reentrancy).
    let head_g = queue_scalar(gen, "__ts_mt_head");
    let tail_g = queue_scalar(gen, "__ts_mt_tail");
    gen.builder.position_at_end(header);
    let head = load_i64(gen, head_g, "drain.head")?;
    let tail = load_i64(gen, tail_g, "drain.tail")?;
    let more = gen
        .builder
        .build_int_compare(IntPredicate::ULT, head, tail, "drain.more")
        .map_err(|e| anyhow!("drain cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(more, body, exit)
        .map_err(|e| anyhow!("drain br: {e:?}"))?;

    gen.builder.position_at_end(body);
    // Claim slot (head++) before running (reentrant enqueue appends).
    let one = i64t.const_int(1, false);
    let claimed = head;
    let advanced = gen
        .builder
        .build_int_add(head, one, "drain.adv")
        .map_err(|e| anyhow!("drain inc: {e:?}"))?;
    gen.builder
        .build_store(head_g, advanced)
        .map_err(|e| anyhow!("drain store: {e:?}"))?;

    let kinds = queue_global(gen, "__ts_mt_kind", false);
    let fns = queue_global(gen, "__ts_mt_fn", false);
    let args = queue_global(gen, "__ts_mt_arg", true);
    let auxs = queue_global(gen, "__ts_mt_aux", false);
    let arities = queue_global(gen, "__ts_mt_arity", false);
    let envs = queue_global(gen, "__ts_mt_env", false);
    let kind = load_i64(gen, queue_slot(gen, kinds, false, claimed, "drain.kind.p")?, "drain.kind")?;
    let fn_addr = load_i64(gen, queue_slot(gen, fns, false, claimed, "drain.fn.p")?, "drain.fn")?;
    let arg = load_f64(gen, queue_slot(gen, args, true, claimed, "drain.arg.p")?, "drain.arg")?;
    let aux = load_i64(gen, queue_slot(gen, auxs, false, claimed, "drain.aux.p")?, "drain.aux")?;
    let arity = load_i64(gen, queue_slot(gen, arities, false, claimed, "drain.arity.p")?, "drain.arity")?;
    let env_bits = load_i64(gen, queue_slot(gen, envs, false, claimed, "drain.env.p")?, "drain.env")?;
    let env = gen
        .builder
        .build_int_to_ptr(
            env_bits,
            gen.context.ptr_type(AddressSpace::default()),
            "drain.env.p",
        )
        .map_err(|e| anyhow!("inttoptr: {e:?}"))?;

    // Dispatch on kind: DIRECT / THEN / FINALLY_*.
    let is_then = gen
        .builder
        .build_int_compare(IntPredicate::EQ, kind, i64t.const_int(Q_THEN, false), "drain.then")
        .map_err(|e| anyhow!("drain cmp: {e:?}"))?;
    let is_fin = gen
        .builder
        .build_int_compare(IntPredicate::UGE, kind, i64t.const_int(Q_FINALLY_OK, false), "drain.fin")
        .map_err(|e| anyhow!("drain cmp: {e:?}"))?;
    let then_bb = gen.context.append_basic_block(fv, "drain.then");
    let fin_bb = gen.context.append_basic_block(fv, "drain.fin");
    let direct_bb = gen.context.append_basic_block(fv, "drain.direct");
    let back_bb = gen.context.append_basic_block(fv, "drain.back");
    gen.builder
        .build_conditional_branch(is_then, then_bb, direct_bb)
        .map_err(|e| anyhow!("drain br: {e:?}"))?;
    // NOTE: FINALLY_* share the direct path shape with result routing —
    // handled below by re-checking inside direct_bb.
    // (FINALLY dispatch: re-route from a dedicated router block so
    // no block branches to itself.)
    let route_bb = gen.context.append_basic_block(fv, "drain.route");
    let direct_impl_bb = gen.context.append_basic_block(fv, "drain.direct.impl");
    gen.builder.position_at_end(direct_bb);
    gen.builder
        .build_unconditional_branch(route_bb)
        .map_err(|e| anyhow!("drain route: {e:?}"))?;
    gen.builder.position_at_end(route_bb);
    gen.builder
        .build_conditional_branch(is_fin, fin_bb, direct_impl_bb)
        .map_err(|e| anyhow!("drain br: {e:?}"))?;

    // DIRECT: call fn(arg) (arity 0 → no args), ignore the result.
    gen.builder.position_at_end(direct_impl_bb);
    call_user_fn(gen, fn_addr, arity, arg, env, "drain.direct.call")?;
    gen.builder
        .build_unconditional_branch(back_bb)
        .map_err(|e| anyhow!("drain back: {e:?}"))?;

    // FINALLY_OK: run cb for effect, resolve child with arg.
    // FINALLY_REJ: run cb for effect, reject child with arg (already
    // counted at enqueue time).
    gen.builder.position_at_end(fin_bb);
    let is_rej = gen
        .builder
        .build_int_compare(
            IntPredicate::EQ,
            kind,
            i64t.const_int(Q_FINALLY_REJ, false),
            "drain.rej",
        )
        .map_err(|e| anyhow!("drain cmp: {e:?}"))?;
    let fin_call_bb = gen.context.append_basic_block(fv, "drain.fin.call");
    let fin_settle_bb = gen.context.append_basic_block(fv, "drain.fin.settle");
    let has_cb = gen
        .builder
        .build_int_compare(
            IntPredicate::NE,
            fn_addr,
            i64t.const_zero(),
            "drain.hascb",
        )
        .map_err(|e| anyhow!("drain cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(has_cb, fin_call_bb, fin_settle_bb)
        .map_err(|e| anyhow!("drain br: {e:?}"))?;
    gen.builder.position_at_end(fin_call_bb);
    call_user_fn(gen, fn_addr, arity, arg, env, "drain.fin.call")?;
    gen.builder
        .build_unconditional_branch(fin_settle_bb)
        .map_err(|e| anyhow!("drain settle: {e:?}"))?;
    gen.builder.position_at_end(fin_settle_bb);
    let fin_ok_bb = gen.context.append_basic_block(fv, "drain.fin.ok");
    let fin_rej_bb = gen.context.append_basic_block(fv, "drain.fin.rej");
    gen.builder
        .build_conditional_branch(is_rej, fin_rej_bb, fin_ok_bb)
        .map_err(|e| anyhow!("drain br: {e:?}"))?;
    gen.builder.position_at_end(fin_ok_bb);
    resolve_with(gen, aux, 1.0, arg)?;
    gen.builder
        .build_unconditional_branch(back_bb)
        .map_err(|e| anyhow!("drain back: {e:?}"))?;
    gen.builder.position_at_end(fin_rej_bb);
    resolve_with(gen, aux, 2.0, arg)?;
    gen.builder
        .build_unconditional_branch(back_bb)
        .map_err(|e| anyhow!("drain back: {e:?}"))?;

    // THEN: r = fn ? fn(arg) : arg; resolve child(aux) with r.
    gen.builder.position_at_end(then_bb);
    let has_fn = gen
        .builder
        .build_int_compare(
            IntPredicate::NE,
            fn_addr,
            i64t.const_zero(),
            "drain.hasfn",
        )
        .map_err(|e| anyhow!("drain cmp: {e:?}"))?;
    let call_bb = gen.context.append_basic_block(fv, "drain.then.call");
    let pass_bb = gen.context.append_basic_block(fv, "drain.then.pass");
    let resolve_bb = gen.context.append_basic_block(fv, "drain.then.resolve");
    gen.builder
        .build_conditional_branch(has_fn, call_bb, pass_bb)
        .map_err(|e| anyhow!("drain br: {e:?}"))?;
    gen.builder.position_at_end(call_bb);
    let r1 = call_user_fn(gen, fn_addr, arity, arg, env, "drain.then.call")?;
    let call_end = gen.builder.get_insert_block().expect("call end");
    gen.builder
        .build_unconditional_branch(resolve_bb)
        .map_err(|e| anyhow!("drain resolve: {e:?}"))?;
    gen.builder.position_at_end(pass_bb);
    gen.builder
        .build_unconditional_branch(resolve_bb)
        .map_err(|e| anyhow!("drain resolve: {e:?}"))?;
    gen.builder.position_at_end(resolve_bb);
    let rphi = gen
        .builder
        .build_phi(f64t, "drain.then.r")
        .map_err(|e| anyhow!("drain phi: {e:?}"))?;
    rphi.add_incoming(&[(&r1, call_end), (&arg, pass_bb)]);
    let r = match rphi.as_basic_value() {
        BasicValueEnum::FloatValue(f) => f,
        other => anyhow::bail!("then result is not f64: {other:?}"),
    };
    resolve_with(gen, aux, 1.0, r)?;
    gen.builder
        .build_unconditional_branch(back_bb)
        .map_err(|e| anyhow!("drain back: {e:?}"))?;

    gen.builder.position_at_end(back_bb);
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("drain loop: {e:?}"))?;
    gen.builder.position_at_end(exit);
    gen.builder
        .build_return(None)
        .map_err(|e| anyhow!("drain return: {e:?}"))?;
    if let Some(bb) = caller {
        gen.builder.position_at_end(bb);
    }
    Ok(())
}

/// Call a user function by address with 0–1 numeric args plus the hidden
/// closure env (null for capture-free callbacks).
pub(crate) fn call_user_fn<'ctx>(
    gen: &mut Gen<'ctx>,
    fn_addr: IntValue<'ctx>,
    arity: IntValue<'ctx>,
    arg: FloatValue<'ctx>,
    env: PointerValue<'ctx>,
    what: &str,
) -> Result<FloatValue<'ctx>> {
    let i64t = gen.context.i64_type();
    let f64t = gen.context.f64_type();
    let parent = gen.current_fn()?;
    let zero_bb = gen.context.append_basic_block(parent, "call.zero");
    let one_bb = gen.context.append_basic_block(parent, "call.one");
    let merge_bb = gen.context.append_basic_block(parent, "call.merge");
    let is_zero = gen
        .builder
        .build_int_compare(IntPredicate::EQ, arity, i64t.const_zero(), "call.arity")
        .map_err(|e| anyhow!("arity cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(is_zero, zero_bb, one_bb)
        .map_err(|e| anyhow!("arity br: {e:?}"))?;
    gen.builder.position_at_end(zero_bb);
    let ptr_t: inkwell::types::BasicMetadataTypeEnum<'ctx> =
        gen.context.ptr_type(AddressSpace::default()).into();
    let num_t: inkwell::types::BasicMetadataTypeEnum<'ctx> = f64t.into();
    let f0t = f64t.fn_type(&[ptr_t], false);
    let f0 = gen
        .builder
        .build_int_to_ptr(fn_addr, gen.context.ptr_type(AddressSpace::default()), "call.f0")
        .map_err(|e| anyhow!("inttoptr: {e:?}"))?;
    let r0 = gen
        .builder
        .build_indirect_call(f0t, f0, &[env.into()], what)
        .map_err(|e| anyhow!("indirect call: {e:?}"))?;
    let r0 = match r0.try_as_basic_value().basic() {
        Some(BasicValueEnum::FloatValue(f)) => f,
        other => anyhow::bail!("callback did not return f64: {other:?}"),
    };
    gen.builder
        .build_unconditional_branch(merge_bb)
        .map_err(|e| anyhow!("call merge: {e:?}"))?;
    let zero_end = gen.builder.get_insert_block().expect("zero end");
    gen.builder.position_at_end(one_bb);
    let f1t = f64t.fn_type(&[num_t, ptr_t], false);
    let f1 = gen
        .builder
        .build_int_to_ptr(fn_addr, gen.context.ptr_type(AddressSpace::default()), "call.f1")
        .map_err(|e| anyhow!("inttoptr: {e:?}"))?;
    let r1 = gen
        .builder
        .build_indirect_call(f1t, f1, &[arg.into(), env.into()], what)
        .map_err(|e| anyhow!("indirect call: {e:?}"))?;
    let r1 = match r1.try_as_basic_value().basic() {
        Some(BasicValueEnum::FloatValue(f)) => f,
        other => anyhow::bail!("callback did not return f64: {other:?}"),
    };
    gen.builder
        .build_unconditional_branch(merge_bb)
        .map_err(|e| anyhow!("call merge: {e:?}"))?;
    let one_end = gen.builder.get_insert_block().expect("one end");
    gen.builder.position_at_end(merge_bb);
    let phi = gen
        .builder
        .build_phi(f64t, "call.phi")
        .map_err(|e| anyhow!("call phi: {e:?}"))?;
    phi.add_incoming(&[(&r0, zero_end), (&r1, one_end)]);
    // Callbacks run outside any try — a throw is uncaught (loud trap).
    let set = gen.throw_flag_set()?;
    let parent = gen.current_fn()?;
    let cont_bb = gen.context.append_basic_block(parent, "call.cont");
    let trap_bb = gen.context.append_basic_block(parent, "call.trap");
    gen.builder
        .build_conditional_branch(set, trap_bb, cont_bb)
        .map_err(|e| anyhow!("call br: {e:?}"))?;
    gen.builder.position_at_end(trap_bb);
    gen.uncaught_trap()?;
    gen.builder.position_at_end(cont_bb);
    match phi.as_basic_value() {
        BasicValueEnum::FloatValue(f) => Ok(f),
        other => anyhow::bail!("call result is not f64: {other:?}"),
    }
}

/// Resolve the promise at `child_bits` with `(state, value)`.
fn resolve_with<'ctx>(
    gen: &mut Gen<'ctx>,
    child_bits: IntValue<'ctx>,
    state: f64,
    value: FloatValue<'ctx>,
) -> Result<()> {
    let child = gen
        .builder
        .build_int_to_ptr(
            child_bits,
            gen.context.ptr_type(AddressSpace::default()),
            "child.ptr",
        )
        .map_err(|e| anyhow!("inttoptr: {e:?}"))?;
    let sty = struct_ty(gen);
    let state_p = field(gen, sty, child, F_STATE, "child.state")?;
    gen.builder
        .build_store(state_p, gen.context.f64_type().const_float(state))
        .map_err(|e| anyhow!("resolve store: {e:?}"))?;
    let value_p = field(gen, sty, child, F_VALUE, "child.value")?;
    gen.builder
        .build_store(value_p, value)
        .map_err(|e| anyhow!("resolve store: {e:?}"))?;
    Ok(())
}

/// Numeric-callback candidates: plain 0–1 arg all-`f64` functions
/// returning `f64` (queue payloads and promise values are doubles).
fn callback_candidates(gen: &Gen<'_>) -> Vec<(String, u64, u64)> {
    let mut out = Vec::new();
    for q in gen.func_names.iter() {
        if gen.async_fns.contains(q) || gen.generators.contains(q) {
            continue;
        }
        let ar = match gen.func_arity.get(q) {
            Some(a) => u64::from(*a),
            None => continue,
        };
        if ar > 1 {
            continue;
        }
        let kinds = match gen.func_param_kinds.get(q) {
            Some(k) => k,
            None => continue,
        };
        if kinds.iter().any(|k| *k != super::ValKind::Num) {
            continue;
        }
        if gen.func_ret_kind.get(q).copied().unwrap_or(super::ValKind::Num)
            != super::ValKind::Num
        {
            continue;
        }
        let id = match gen.func_ids.get(q) {
            Some(id) => u64::from(*id),
            None => continue,
        };
        out.push((q.clone(), id, ar));
    }
    out.sort_by_key(|(_, id, _)| *id);
    out
}

/// Resolve a callback to `(address, env, user-arity)`: named functions
/// (scope-aware, nested included) get their address + rebuilt env;
/// closure bindings contribute their stored env.
pub(crate) fn callback_addr<'ctx>(
    gen: &mut Gen<'ctx>,
    name: &str,
    what: &str,
) -> Result<(IntValue<'ctx>, IntValue<'ctx>, u64)> {
    // Closure binding first (boxes, then locals) — mirrors lookup.
    // Singleton tracked sets resolve exactly (factory results).
    if let Some(set) = gen.var_fn_set.get(name).cloned() {
        if set.len() == 1 {
            let q = set.into_iter().next().expect("singleton");
            let fv = *gen.functions.get(&q).ok_or_else(|| {
                anyhow!("{what} callback `{q}` was not pre-declared (compiler bug)")
            })?;
            // Env from the live closure value (same cells by construction).
            let base = if let Some(b) = gen.boxes.get(name).copied() {
                match gen.load_boxed(name, b)? {
                    super::Val::Func(p) => p,
                    _ => anyhow::bail!("{what} callback `{name}` is not a function"),
                }
            } else if let Some(slot) = gen.vars.get(name).copied() {
                match gen.load_var(name, slot)? {
                    super::Val::Func(p) => p,
                    _ => anyhow::bail!("{what} callback `{name}` is not a function"),
                }
            } else {
                anyhow::bail!("{what} callback `{name}` is not defined");
            };
            let (_, env) = gen.open_closure(base)?;
            return callback_exact(gen, &q, env, what);
        }
    }
    if let Some(b) = gen.boxes.get(name).copied() {
        if let super::Val::Func(p) = gen.load_boxed(name, b)? {
            return callback_closure(gen, p, what);
        }
        anyhow::bail!("{what} callback `{name}` is not a function");
    }
    if let Some(slot) = gen.vars.get(name).copied() {
        if slot.kind == super::ValKind::Func {
            if let super::Val::Func(p) = gen.load_var(name, slot)? {
                return callback_closure(gen, p, what);
            }
            anyhow::bail!("{what} callback `{name}` is not a function");
        }
    }
    let qual = gen.resolve_fn(name).ok_or_else(|| {
        anyhow!("{what} needs a function (got `{name}` — named functions, arrows, and bindings all qualify)")
    })?;
    let fv = *gen.functions.get(&qual).ok_or_else(|| {
        anyhow!("{what} callback `{qual}` was not pre-declared (compiler bug)")
    })?;
    // Rebuilt env (null for capture-free) keeps nested callbacks working.
    let env = gen.closure_env_for(&qual)?;
    finish_callback(gen, &qual, fv, env, what)
}

/// Exact callback for a statically-known qual: address + live env +
/// arity (no switch — the target is certain).
fn callback_exact<'ctx>(
    gen: &mut Gen<'ctx>,
    qual: &str,
    env: PointerValue<'ctx>,
    what: &str,
) -> Result<(IntValue<'ctx>, IntValue<'ctx>, u64)> {
    let fv = *gen.functions.get(qual).ok_or_else(|| {
        anyhow!("{what} callback `{qual}` was not pre-declared (compiler bug)")
    })?;
    finish_callback(gen, qual, fv, env, what)
}

/// Address + env for an already-lowered closure value: switch on the id
/// over numeric-callback candidates (jump-table, trap on unknown).
fn callback_closure<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    what: &str,
) -> Result<(IntValue<'ctx>, IntValue<'ctx>, u64)> {
    let (id64, env) = gen.open_closure(base)?;
    let cands = callback_candidates(gen);
    if cands.is_empty() {
        anyhow::bail!("{what}: no 0–1 numeric callbacks available");
    }
    let mut arities: Vec<u64> = cands.iter().map(|(_, _, ar)| *ar).collect();
    arities.sort();
    arities.dedup();
    if arities.len() != 1 {
        anyhow::bail!(
            "{what}: closure callback has ambiguous arity (keep 0-arg and 1-arg callbacks separate)"
        );
    }
    let parent = gen.current_fn()?;
    let i64t = gen.context.i64_type();
    let merge = gen.context.append_basic_block(parent, "cb.merge");
    let trap = gen.context.append_basic_block(parent, "cb.trap");
    let mut blocks = Vec::with_capacity(cands.len());
    for _ in &cands {
        blocks.push(gen.context.append_basic_block(parent, "cb.case"));
    }
    let cases: Vec<(inkwell::values::IntValue<'ctx>, inkwell::basic_block::BasicBlock<'ctx>)> =
        cands
            .iter()
            .map(|(_, id, _)| i64t.const_int(*id, false))
            .zip(blocks.iter().copied())
            .collect();
    gen.builder
        .build_switch(id64, trap, &cases)
        .map_err(|e| anyhow!("cb switch: {e:?}"))?;
    gen.builder.position_at_end(trap);
    let trap_fn = crate::codegen::heap::trap_fn(gen);
    gen.builder
        .build_call(trap_fn, &[], "cb.bad")
        .map_err(|e| anyhow!("trap: {e:?}"))?;
    gen.builder
        .build_unreachable()
        .map_err(|e| anyhow!("unreachable: {e:?}"))?;
    let mut incoming = Vec::with_capacity(cands.len());
    for ((q, _, _), bb) in cands.iter().zip(blocks.iter()) {
        gen.builder.position_at_end(*bb);
        let fv = *gen.functions.get(q).expect("candidate fn");
        let addr = gen
            .builder
            .build_ptr_to_int(
                fv.as_global_value().as_pointer_value(),
                i64t,
                "cb.addr",
            )
            .map_err(|e| anyhow!("fn addr: {e:?}"))?;
        let end = gen.builder.get_insert_block().expect("case end");
        incoming.push((addr, end));
        gen.builder
            .build_unconditional_branch(merge)
            .map_err(|e| anyhow!("cb merge: {e:?}"))?;
    }
    gen.builder.position_at_end(merge);
    let phi = gen
        .builder
        .build_phi(i64t, "cb.phi")
        .map_err(|e| anyhow!("phi: {e:?}"))?;
    let refs: Vec<(
        &dyn inkwell::values::BasicValue<'ctx>,
        inkwell::basic_block::BasicBlock<'ctx>,
    )> = incoming
        .iter()
        .map(|(v, b)| (v as &dyn inkwell::values::BasicValue<'ctx>, *b))
        .collect();
    phi.add_incoming(&refs);
    let addr = match phi.as_basic_value() {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("callback phi not i64: {other:?}"),
    };
    let env_bits = gen
        .builder
        .build_ptr_to_int(env, i64t, "cb.env")
        .map_err(|e| anyhow!("env bits: {e:?}"))?;
    Ok((addr, env_bits, arities[0]))
}

/// Finish a statically-known callback: address + env bits + shape checks
/// (0–1 numeric params, numeric return — queue payloads are `f64`).
fn finish_callback<'ctx>(
    gen: &mut Gen<'ctx>,
    qual: &str,
    fv: FunctionValue<'ctx>,
    env: PointerValue<'ctx>,
    what: &str,
) -> Result<(IntValue<'ctx>, IntValue<'ctx>, u64)> {
    let arity = gen.func_arity.get(qual).copied().unwrap_or(0) as u64;
    if arity > 1 {
        anyhow::bail!("{what} callback `{qual}` must take 0–1 arguments");
    }
    let kinds = gen
        .func_param_kinds
        .get(qual)
        .cloned()
        .unwrap_or_default();
    if kinds.iter().any(|k| *k != super::ValKind::Num) {
        anyhow::bail!("{what} callback `{qual}` must take numbers (queue payloads are f64)");
    }
    if gen.func_ret_kind.get(qual).copied().unwrap_or(super::ValKind::Num)
        != super::ValKind::Num
    {
        anyhow::bail!("{what} callback `{qual}` must return a number");
    }
    let addr = gen
        .builder
        .build_ptr_to_int(
            fv.as_global_value().as_pointer_value(),
            gen.context.i64_type(),
            "cb.addr",
        )
        .map_err(|e| anyhow!("fn addr: {e:?}"))?;
    let env_bits = gen
        .builder
        .build_ptr_to_int(env, gen.context.i64_type(), "cb.env")
        .map_err(|e| anyhow!("env bits: {e:?}"))?;
    Ok((addr, env_bits, arity))
}

/// Callback argument: identifiers (named or closure bindings), arrows,
/// and function expressions (lowered inline, capturing).
pub(crate) fn callback_arg<'ctx>(
    gen: &mut Gen<'ctx>,
    e: &oxc_ast::ast::Expression<'_>,
    what: &str,
) -> Result<(IntValue<'ctx>, IntValue<'ctx>, u64)> {
    use oxc_ast::ast::Expression as E;
    match e {
        E::Identifier(id) => {
            let name = id.name.as_str();
            if let Some(b) = gen.boxes.get(name).copied() {
                if let super::Val::Func(p) = gen.load_boxed(name, b)? {
                    return callback_closure(gen, p, what);
                }
                anyhow::bail!("{what} callback `{name}` is not a function");
            }
            if let Some(slot) = gen.vars.get(name).copied() {
                if slot.kind == super::ValKind::Func {
                    if let super::Val::Func(p) = gen.load_var(name, slot)? {
                        return callback_closure(gen, p, what);
                    }
                    anyhow::bail!("{what} callback `{name}` is not a function");
                }
            }
            callback_addr(gen, name, what)
        }
        E::ArrowFunctionExpression(a) => {
            let (v, qual) = gen.lower_arrow_forced(a, None)?;
            match v {
                super::Val::Func(p) => {
                    let (_, env) = gen.open_closure(p)?;
                    callback_exact(gen, &qual, env, what)
                }
                _ => unreachable!("arrows yield closures"),
            }
        }
        E::FunctionExpression(f) => {
            let (v, qual) = gen.lower_funexpr_forced(f, None)?;
            match v {
                super::Val::Func(p) => {
                    let (_, env) = gen.open_closure(p)?;
                    callback_exact(gen, &qual, env, what)
                }
                _ => unreachable!("funexprs yield closures"),
            }
        }
        _ => anyhow::bail!("{what} needs a function (named, arrow, or binding)"),
    }
}

// ---------------------------------------------------------------------------
// Promise methods.
// ---------------------------------------------------------------------------

/// Read `{state, value}` of a promise object.
fn read_promise<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
) -> Result<(FloatValue<'ctx>, FloatValue<'ctx>)> {
    let sty = struct_ty(gen);
    let state = load_f64(gen, field(gen, sty, base, F_STATE, "p.state")?, "p.state")?;
    let value = load_f64(gen, field(gen, sty, base, F_VALUE, "p.value")?, "p.value")?;
    Ok((state, value))
}

/// Allocate a pending child promise; returns `(child ptr, child bits)`.
fn new_child<'ctx>(
    gen: &mut Gen<'ctx>,
) -> Result<(PointerValue<'ctx>, IntValue<'ctx>)> {    ensure_shape(gen);
    let sty = struct_ty(gen);
    let child = heap::ts_alloc(gen, sty.size_of().expect("sized"), "promise.child")?;
    let zero = gen.context.f64_type().const_float(0.0);
    for i in 0..6u32 {
        let fp = field(gen, sty, child, i, "child.init")?;
        gen.builder
            .build_store(fp, zero)
            .map_err(|e| anyhow!("child init: {e:?}"))?;
    }
    let bits = gen
        .builder
        .build_ptr_to_int(child, gen.context.i64_type(), "child.bits")
        .map_err(|e| anyhow!("ptrtoint: {e:?}"))?;
    Ok((child, bits))
}

/// `p.then(onF, onR?)` — always async (microtask), child pending now.
pub(crate) fn lower_then<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    shape_id: u32,
    args: &[Argument<'_>],
) -> Result<Val<'ctx>> {
    if args.is_empty() || args.len() > 2 {
        anyhow::bail!("then() takes 1–2 callbacks");
    }
    let on_f = if let Some(e) = args[0].as_expression() {
        match e {
            oxc_ast::ast::Expression::Identifier(id)
                if id.name.as_str() == "undefined" =>
            {
                None
            }
            _ => Some(e),
        }
    } else {
        anyhow::bail!("then() callbacks must be named functions")
    };
    let on_r = args.get(1).and_then(|a| a.as_expression());
    let (state, value) = read_promise(gen, base)?;
    let one = gen.context.f64_type().const_float(1.0);
    let two = gen.context.f64_type().const_float(2.0);
    let is_resolved = gen
        .builder
        .build_float_compare(FloatPredicate::OEQ, state, one, "then.resolved")
        .map_err(|e| anyhow!("then cmp: {e:?}"))?;
    let is_rejected = gen
        .builder
        .build_float_compare(FloatPredicate::OEQ, state, two, "then.rejected")
        .map_err(|e| anyhow!("then cmp: {e:?}"))?;

    let (_, child_bits) = new_child(gen)?;
    let child = child_ptr_of(gen, child_bits)?;
    let parent = gen.current_fn()?;

    // Two cases (parent state is synchronously readable in phase 1).
    let res_bb = gen.context.append_basic_block(parent, "then.resolved");
    let rej_bb = gen.context.append_basic_block(parent, "then.rejected");
    let done_bb = gen.context.append_basic_block(parent, "then.done");
    gen.builder
        .build_conditional_branch(is_resolved, res_bb, rej_bb)
        .map_err(|e| anyhow!("then br: {e:?}"))?;

    // Resolved: enqueue THEN with on_f (or passthrough when absent).
    gen.builder.position_at_end(res_bb);
    let (fn_addr, fn_env, arity) = match on_f {
        Some(e) => {
            let (a, ae, ar) = callback_arg(gen, e, "then")?;
            (a, ae, ar)
        }
        None => (
            gen.context.i64_type().const_zero(),
            gen.context.i64_type().const_zero(),
            0,
        ),
    };
    enqueue(gen, Q_THEN, fn_addr, value, child_bits, arity, fn_env)?;
    gen.builder
        .build_unconditional_branch(done_bb)
        .map_err(|e| anyhow!("then done: {e:?}"))?;

    // Rejected: with on_r → handled + enqueue; else propagate rejection
    // to the child now (loud at drain end unless caught downstream).
    gen.builder.position_at_end(rej_bb);
    if let Some(e) = on_r {
        let (fn_addr, fn_env, arity) = callback_arg(gen, e, "then")?;
        bump_unhandled(gen, -1)?;
        enqueue(gen, Q_THEN, fn_addr, value, child_bits, arity, fn_env)?;
    } else {
        resolve_with(gen, child_bits, 2.0, value)?;
        bump_unhandled(gen, 1)?;
    }
    gen.builder
        .build_unconditional_branch(done_bb)
        .map_err(|e| anyhow!("then done: {e:?}"))?;
    gen.builder.position_at_end(done_bb);
    Ok(Val::Obj { ptr: child, shape: shape_id })
}

/// `p.finally(cb)` — runs `cb` for effect, passes parent settlement
/// through to the child (rejection handling transfers like `catch`).
pub(crate) fn lower_finally<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    shape_id: u32,
    args: &[Argument<'_>],
) -> Result<Val<'ctx>> {
    let cb = if args.is_empty() {
        None
    } else {
        if args.len() > 1 {
            anyhow::bail!("finally() takes 0–1 callbacks");
        }
        let e = super::argument_to_expression(&args[0])?;
        match e {
            oxc_ast::ast::Expression::Identifier(id)
                if id.name.as_str() == "undefined" =>
            {
                None
            }
            _ => Some(e),
        }
    };
    let (state, value) = read_promise(gen, base)?;
    let one = gen.context.f64_type().const_float(1.0);
    let is_resolved = gen
        .builder
        .build_float_compare(FloatPredicate::OEQ, state, one, "fin.resolved")
        .map_err(|e| anyhow!("finally cmp: {e:?}"))?;
    let (_, child_bits) = new_child(gen)?;
    let child = child_ptr_of(gen, child_bits)?;
    let (fn_addr, fn_env, arity) = match cb {
        Some(e) => {
            let (a, ae, ar) = callback_arg(gen, e, "finally")?;
            (a, ae, ar)
        }
        None => (
            gen.context.i64_type().const_zero(),
            gen.context.i64_type().const_zero(),
            0,
        ),
    };
    let parent = gen.current_fn()?;
    let ok_bb = gen.context.append_basic_block(parent, "fin.ok");
    let rej_bb = gen.context.append_basic_block(parent, "fin.rej");
    let done_bb = gen.context.append_basic_block(parent, "fin.done");
    gen.builder
        .build_conditional_branch(is_resolved, ok_bb, rej_bb)
        .map_err(|e| anyhow!("finally br: {e:?}"))?;
    gen.builder.position_at_end(ok_bb);
    enqueue(gen, Q_FINALLY_OK, fn_addr, value, child_bits, arity, fn_env)?;
    gen.builder
        .build_unconditional_branch(done_bb)
        .map_err(|e| anyhow!("finally done: {e:?}"))?;
    gen.builder.position_at_end(rej_bb);
    // Rejection passes through: transfer handling, reject the child.
    bump_unhandled(gen, -1)?;
    enqueue(gen, Q_FINALLY_REJ, fn_addr, value, child_bits, arity, fn_env)?;
    bump_unhandled(gen, 1)?;
    gen.builder
        .build_unconditional_branch(done_bb)
        .map_err(|e| anyhow!("finally done: {e:?}"))?;
    gen.builder.position_at_end(done_bb);
    Ok(Val::Obj { ptr: child, shape: shape_id })
}

fn child_ptr_of<'ctx>(
    gen: &mut Gen<'ctx>,
    bits: IntValue<'ctx>,
) -> Result<PointerValue<'ctx>> {
    Ok(gen
        .builder
        .build_int_to_ptr(
            bits,
            gen.context.ptr_type(AddressSpace::default()),
            "child.ptr",
        )
        .map_err(|e| anyhow!("inttoptr: {e:?}"))?)
}

/// `p.catch(onR)` / `p.finally(cb)` — thin wrappers over `then`.
pub(crate) fn lower_catch<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    shape_id: u32,
    args: &[Argument<'_>],
) -> Result<Val<'ctx>> {
    if args.len() != 1 {
        anyhow::bail!("catch() takes exactly 1 callback");
    }
    let e = super::argument_to_expression(&args[0])?;
    let (state, value) = read_promise(gen, base)?;
    let two = gen.context.f64_type().const_float(2.0);
    let is_rejected = gen
        .builder
        .build_float_compare(FloatPredicate::OEQ, state, two, "catch.rej")
        .map_err(|e| anyhow!("catch cmp: {e:?}"))?;
    let (_, child_bits) = new_child(gen)?;
    let child = child_ptr_of(gen, child_bits)?;
    let parent = gen.current_fn()?;
    let hit_bb = gen.context.append_basic_block(parent, "catch.hit");
    let miss_bb = gen.context.append_basic_block(parent, "catch.miss");
    let done_bb = gen.context.append_basic_block(parent, "catch.done");
    gen.builder
        .build_conditional_branch(is_rejected, hit_bb, miss_bb)
        .map_err(|e| anyhow!("catch br: {e:?}"))?;
    gen.builder.position_at_end(hit_bb);
    let (fn_addr, fn_env, arity) = callback_arg(gen, e, "catch")?;
    // Mark the parent handled (no unhandled-rejection trap).
    bump_unhandled(gen, -1)?;
    enqueue(gen, Q_THEN, fn_addr, value, child_bits, arity, fn_env)?;
    gen.builder
        .build_unconditional_branch(done_bb)
        .map_err(|e| anyhow!("catch done: {e:?}"))?;
    gen.builder.position_at_end(miss_bb);
    // Resolved parent: child resolves with the same value — still via
    // the queue so chained `.then` order stays FIFO.
    let zero_addr = gen.context.i64_type().const_zero();
    enqueue(gen, Q_THEN, zero_addr, value, child_bits, 0, zero_addr)?;
    gen.builder
        .build_unconditional_branch(done_bb)
        .map_err(|e| anyhow!("catch done: {e:?}"))?;
    gen.builder.position_at_end(done_bb);
    Ok(Val::Obj { ptr: child, shape: shape_id })
}

/// `await e` — value extraction + microtask checkpoint. Only valid in
/// `async` functions and at module top level (TLA).
pub(crate) fn lower_await<'ctx>(
    gen: &mut Gen<'ctx>,
    e: &oxc_ast::ast::Expression<'_>,
) -> Result<FloatValue<'ctx>> {
    match gen.async_cx {
        Some(false) => anyhow::bail!("await outside an async function (or module top level)"),
        _ => {}
    }
    match gen.compile_expression(e)? {
        Val::Num(f) => {
            drain_microtasks(gen)?;
            Ok(f)
        }
        Val::Obj { ptr, shape } => {
            let class = gen.shapes[shape as usize].class.clone();
            if class.as_deref() != Some(PROMISE) {
                anyhow::bail!("await needs a value or a promise");
            }
            // Drain first: pending promises may resolve through queued
            // microtasks (e.g. `.then` chains) before we inspect them.
            drain_microtasks(gen)?;
            let (state, value) = read_promise(gen, ptr)?;
            let one = gen.context.f64_type().const_float(1.0);
            let two = gen.context.f64_type().const_float(2.0);
            let resolved = gen
                .builder
                .build_float_compare(FloatPredicate::OEQ, state, one, "await.ok")
                .map_err(|e| anyhow!("await cmp: {e:?}"))?;
            let rejected = gen
                .builder
                .build_float_compare(FloatPredicate::OEQ, state, two, "await.rej")
                .map_err(|e| anyhow!("await cmp: {e:?}"))?;
            let parent = gen.current_fn()?;
            let ok_bb = gen.context.append_basic_block(parent, "await.ok");
            let rej_bb = gen.context.append_basic_block(parent, "await.rej");
            let throw_bb = gen.context.append_basic_block(parent, "await.throw");
            let pend_bb = gen.context.append_basic_block(parent, "await.pend");
            let merge_bb = gen.context.append_basic_block(parent, "await.merge");
            // Resolved → value; rejected → throw-conversion (catchable via
            // try/catch, else async rejection / uncaught trap); pending →
            // loud trap (no async IO in V0).
            gen.builder
                .build_conditional_branch(resolved, ok_bb, rej_bb)
                .map_err(|e| anyhow!("await br: {e:?}"))?;
            gen.builder.position_at_end(rej_bb);
            gen.builder
                .build_conditional_branch(rejected, throw_bb, pend_bb)
                .map_err(|e| anyhow!("await br: {e:?}"))?;
            gen.builder.position_at_end(ok_bb);
            gen.builder
                .build_unconditional_branch(merge_bb)
                .map_err(|e| anyhow!("await merge: {e:?}"))?;
            // Rejected: raise the settlement value as an exception. With
            // try frames this unwinds to the handler; otherwise it
            // propagates (async converts to rejection of the awaiting fn).
            // Either way the rejection is now handled (mirrors .catch()).
            gen.builder.position_at_end(throw_bb);
            bump_unhandled(gen, -1)?;
            gen.store_throw(Val::Num(value))?;
            gen.emit_throw_check()?;
            // Dead continuation (the flag is always set here) — required
            // so every block terminates for verification.
            gen.builder
                .build_unreachable()
                .map_err(|e| anyhow!("unreachable: {e:?}"))?;
            gen.builder.position_at_end(pend_bb);
            // Pending here means never-resolving (no async IO in V0):
            // loud trap (no merge edge — the phi below has one predecessor).
            heap::trap_now(gen)?;
            gen.builder.position_at_end(merge_bb);
            let phi = gen
                .builder
                .build_phi(gen.context.f64_type(), "await.phi")
                .map_err(|e| anyhow!("await phi: {e:?}"))?;
            phi.add_incoming(&[(&value, ok_bb)]);
            match phi.as_basic_value() {
                BasicValueEnum::FloatValue(f) => Ok(f),
                other => anyhow::bail!("await phi not f64: {other:?}"),
            }
        }
        Val::Arr(_) => anyhow::bail!("await needs a value or a promise"),
        Val::Str(_) => anyhow::bail!("await needs a value or a promise"),
        Val::Func(_) => anyhow::bail!("function value not supported here"),
    }
}

/// Print `Promise {42}` (resolved) / `Promise {<pending>}`.
pub(crate) fn print_promise<'ctx>(
    gen: &mut Gen<'ctx>,
    prefix: &str,
    base: PointerValue<'ctx>,
    last: bool,
) -> Result<()> {
    let printf = gen.printf_fn();
    let (state, value) = read_promise(gen, base)?;
    let one = gen.context.f64_type().const_float(1.0);
    let resolved = gen
        .builder
        .build_float_compare(FloatPredicate::OEQ, state, one, "promise.ok")
        .map_err(|e| anyhow!("promise cmp: {e:?}"))?;
    let parent = gen.current_fn()?;
    let ready_bb = gen.context.append_basic_block(parent, "promise.ready");
    let pend_bb = gen.context.append_basic_block(parent, "promise.pend");
    let done_bb = gen.context.append_basic_block(parent, "promise.done");
    gen.builder
        .build_conditional_branch(resolved, ready_bb, pend_bb)
        .map_err(|e| anyhow!("promise br: {e:?}"))?;
    gen.builder.position_at_end(ready_bb);
    let tail = if last { "\n" } else { " " };
    let fmt = gen
        .builder
        .build_global_string_ptr(
            format!("{prefix}Promise {{ %g }}{tail}").as_str(),
            "fmt.promise",
        )
        .map_err(|e| anyhow!("fmt: {e:?}"))?;
    gen.builder
        .build_call(
            printf,
            &[fmt.as_pointer_value().into(), value.into()],
            "promise.print",
        )
        .map_err(|e| anyhow!("printf: {e:?}"))?;
    gen.builder
        .build_unconditional_branch(done_bb)
        .map_err(|e| anyhow!("promise done: {e:?}"))?;
    gen.builder.position_at_end(pend_bb);
    let fmt2 = gen
        .builder
        .build_global_string_ptr(
            format!("{prefix}Promise {{<pending>}}{tail}").as_str(),
            "fmt.promise.pend",
        )
        .map_err(|e| anyhow!("fmt: {e:?}"))?;
    gen.builder
        .build_call(printf, &[fmt2.as_pointer_value().into()], "promise.pend")
        .map_err(|e| anyhow!("printf: {e:?}"))?;
    gen.builder
        .build_unconditional_branch(done_bb)
        .map_err(|e| anyhow!("promise done: {e:?}"))?;
    gen.builder.position_at_end(done_bb);
    Ok(())
}

/// Declare `async name(f64...) -> ptr` (promise object, never f64).
pub(crate) fn declare_async<'a>(
    gen: &mut Gen<'_>,
    name: &str,
    f: &oxc_ast::ast::Function<'a>,
) -> Result<()> {
    if gen.functions.contains_key(name) {
        return Ok(());
    }
    gen.claim(name)?;
    let f64t = gen.context.f64_type();
    let ptr = gen.context.ptr_type(AddressSpace::default());
    // Monomorphized params (shared inference) + hidden trailing `env`
    // so async bodies can host capturing arrows/nested calls uniformly.
    let kinds = gen
        .func_param_kinds
        .get(name)
        .cloned()
        .unwrap_or_else(|| vec![crate::codegen::ValKind::Num; f.params.items.len()]);
    let mut param_tys: Vec<inkwell::types::BasicMetadataTypeEnum> = kinds
        .iter()
        .map(|k| match k {
            crate::codegen::ValKind::Num => f64t.into(),
            _ => ptr.into(),
        })
        .collect();
    param_tys.push(ptr.into());
    let fv = gen
        .module
        .add_function(name, ptr.fn_type(&param_tys, false), None);
    gen.mark_nounwind(fv);
    gen.functions.insert(name.to_string(), fv);
    gen.async_fns.insert(name.to_string());
    if !gen.func_ids.contains_key(name) {
        let id = gen.func_names.len() as u32;
        gen.func_names.push(name.to_string());
        gen.func_ids.insert(name.to_string(), id);
        gen.func_arity
            .insert(name.to_string(), f.params.items.len() as u32);
    }
    for p in f.params.items.iter() {
        let pname = super::binding_name(&p.pattern);
        let declared = p.type_annotation.as_ref().map_or(
            crate::types::LangType::Unknown,
            |a| crate::types::from_ts_annotation(&a.type_annotation),
        );
        gen.type_notes
            .push(crate::types::TypeNote::new(&pname, declared, None));
    }
    Ok(())
}

/// `p.then/catch/finally` dispatch (methods always produce promises).
pub(crate) fn lower_method<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    shape_id: u32,
    method: &str,
    args: &[Argument<'_>],
) -> Result<Val<'ctx>> {
    match method {
        "then" => lower_then(gen, base, shape_id, args),
        "catch" => lower_catch(gen, base, shape_id, args),
        "finally" => lower_finally(gen, base, shape_id, args),
        _ => anyhow::bail!("unknown promise method `{method}` (then/catch/finally)"),
    }
}

/// `Promise.resolve(v)` / `Promise.reject(e)` statics.
pub(crate) fn lower_static<'ctx>(
    gen: &mut Gen<'ctx>,
    method: &str,
    args: &[Argument<'_>],
) -> Result<Val<'ctx>> {
    match method {
        "resolve" => {
            if args.len() != 1 {
                anyhow::bail!("Promise.resolve takes 1 argument");
            }
            let e = super::argument_to_expression(&args[0])?;
            match gen.compile_expression(e)? {
                // Adopting an existing promise returns it as-is (spec).
                v @ Val::Obj { shape, .. } => {
                    let class = gen.shapes[shape as usize].class.clone();
                    if class.as_deref() == Some(PROMISE) {
                        Ok(v)
                    } else {
                        anyhow::bail!("Promise.resolve needs a number or promise")
                    }
                }
                Val::Num(f) => new_resolved(gen, f),
                Val::Arr(_) | Val::Str(_) | Val::Func(_) => {
                    anyhow::bail!("Promise.resolve needs a number or promise")
                }
            }
        }
        "reject" => {
            if args.len() != 1 {
                anyhow::bail!("Promise.reject takes 1 argument");
            }
            let e = super::argument_to_expression(&args[0])?;
            let r = expect_num(gen.compile_expression(e)?, "Promise.reject")?;
            new_rejected(gen, r)
        }
        _ => anyhow::bail!("unknown Promise.{method} (resolve/reject)"),
    }
}

/// `new Promise(executor)` — the executor runs synchronously with
/// resolve/reject closures bound to a fresh pending promise (first
/// settlement wins, like the spec's resolving functions).
/// The executor is an arrow, function expression, or named function
/// taking `(resolve, reject)`; inline ones always qualify (their params
/// are forced to function type — the executor protocol).
pub(crate) fn lower_new<'ctx>(
    gen: &mut Gen<'ctx>,
    args: &[Argument<'_>],
) -> Result<Val<'ctx>> {
    if args.len() != 1 {
        anyhow::bail!("new Promise(executor) takes exactly 1 argument");
    }
    let e = super::argument_to_expression(&args[0])?;
    // Pending promise first (executor may settle it synchronously).
    let shape = ensure_shape(gen);
    let zero = gen.context.f64_type().const_float(0.0);
    let child = alloc_promise(gen, 0.0, zero)?;
    // Child box shared with both resolvers (single home for the cell).
    let child_bits = gen
        .builder
        .build_ptr_to_int(child, gen.context.i64_type(), "newp.bits")
        .map_err(|e| anyhow!("ptrtoint: {e:?}"))?;
    // Resolve/reject synthetics: `(value: number) => number` closures
    // over the child box (registered for indirect dispatch).
    let rq = format!("promise$resolve${}", gen.closure_seq);
    gen.closure_seq += 1;
    let jq = format!("promise$reject${}", gen.closure_seq);
    gen.closure_seq += 1;
    for (q, state, bump) in [(&rq, 1.0f64, false), (&jq, 2.0f64, true)] {
        gen.func_param_names.insert(q.clone(), vec!["value".to_string()]);
        gen.func_param_kinds
            .insert(q.clone(), vec![ValKind::Num]);
        gen.func_ret_kind.insert(q.clone(), ValKind::Num);
        gen.func_flavor.insert(q.clone(), 0);
        gen.capture_order.insert(q.clone(), Vec::new());
        gen.boxed_here.insert(q.clone(), Vec::new());
        gen.fn_tree_children.insert(q.clone(), Vec::new());
        let f64t = gen.context.f64_type();
        let ptr = gen.context.ptr_type(AddressSpace::default());
        let fv = gen.module.add_function(
            q,
            f64t.fn_type(&[f64t.into(), ptr.into()], false),
            None,
        );
        gen.mark_nounwind(fv);
        gen.functions.insert(q.clone(), fv);
        let id = gen.func_names.len() as u32;
        gen.func_names.push(q.clone());
        gen.func_ids.insert(q.clone(), id);
        gen.func_arity.insert(q.clone(), 1);
        define_resolver(gen, q, fv, state, bump)?;
    }
    // Executor closure: forced `(Func, Func)` params (the protocol).
    let exec_closure = lower_executor(gen, e)?;
    // Env carrying the child box for both resolvers.
    let env = {
        let i64t = gen.context.i64_type();
        let ptr_ty = gen.context.ptr_type(AddressSpace::default());
        let base = heap::ts_alloc(gen, i64t.const_int(8, false), "newp.env")?;
        let slot = unsafe {
            gen.builder.build_in_bounds_gep(
                ptr_ty,
                base,
                &[i64t.const_zero()],
                "newp.env.slot",
            )
        }
        .map_err(|e| anyhow!("env gep: {e:?}"))?;
        gen.builder
            .build_store(slot, child)
            .map_err(|e| anyhow!("env store: {e:?}"))?;
        base
    };
    // Resolve/reject closure values handed to the executor.
    let rclo = {
        let id = *gen.func_ids.get(&rq).expect("resolver id");
        Val::Func(gen.make_closure(id, env)?)
    };
    let jclo = {
        let id = *gen.func_ids.get(&jq).expect("resolver id");
        Val::Func(gen.make_closure(id, env)?)
    };
    // Run the executor synchronously. A throwing executor propagates as
    // an exception (the promise stays pending); per spec it would reject,
    // which needs try/catch around construction (planned).
    gen.indirect_call_value(exec_closure, vec![rclo, jclo], "Promise executor")?;
    gen.emit_throw_check()?;
    Ok(Val::Obj { ptr: child, shape })
}

/// Define one promise resolver: settles the child (first wins) and, for
/// rejections, bumps the unhandled counter (catch decrements). The child
/// arrives through the closure env (slot 0) — never baked in (frames are
/// distinct; cross-function values fail verification).
fn define_resolver<'ctx>(
    gen: &mut Gen<'ctx>,
    qual: &str,
    fv: FunctionValue<'ctx>,
    state: f64,
    bump_unhandled_on_settle: bool,
) -> Result<()> {
    let _ = qual;
    let entry = gen.context.append_basic_block(fv, "entry");
    let caller = gen.builder.get_insert_block();
    gen.builder.position_at_end(entry);
    let value = fv
        .get_nth_param(0)
        .ok_or_else(|| anyhow!("resolver missing value param"))?;
    let value = match value {
        BasicValueEnum::FloatValue(f) => f,
        other => anyhow::bail!("resolver value is not f64: {other:?}"),
    };
    let env = fv
        .get_nth_param(1)
        .ok_or_else(|| anyhow!("resolver missing env param"))?;
    let env = match env {
        BasicValueEnum::PointerValue(p) => p,
        other => anyhow::bail!("resolver env is not ptr: {other:?}"),
    };
    let i64t = gen.context.i64_type();
    let ptr_ty = gen.context.ptr_type(AddressSpace::default());
    let cell_p = unsafe {
        gen.builder.build_in_bounds_gep(
            ptr_ty,
            env,
            &[i64t.const_zero()],
            "resolver.env",
        )
    }
    .map_err(|e| anyhow!("env gep: {e:?}"))?;
    let child = gen
        .builder
        .build_load(ptr_ty, cell_p, "resolver.child")
        .map_err(|e| anyhow!("env load: {e:?}"))?;
    let child = match child {
        BasicValueEnum::PointerValue(p) => p,
        other => anyhow::bail!("resolver child is not ptr: {other:?}"),
    };
    let child_bits = gen
        .builder
        .build_ptr_to_int(child, i64t, "resolver.bits")
        .map_err(|e| anyhow!("ptrtoint: {e:?}"))?;
    let sty = struct_ty(gen);
    // First settlement wins: skip when state != pending(0).
    let state_p = field(gen, sty, child, F_STATE, "resolver.state.p")?;
    let cur = load_f64(gen, state_p, "resolver.state")?;
    let settled = gen
        .builder
        .build_float_compare(
            FloatPredicate::ONE,
            cur,
            gen.context.f64_type().const_float(0.0),
            "resolver.settled",
        )
        .map_err(|e| anyhow!("settled cmp: {e:?}"))?;
    let parent = gen.current_fn()?;
    let do_bb = gen.context.append_basic_block(parent, "resolver.do");
    let end_bb = gen.context.append_basic_block(parent, "resolver.end");
    // Settled (nonzero) → skip (first wins); pending → do.
    gen.builder
        .build_conditional_branch(settled, end_bb, do_bb)
        .map_err(|e| anyhow!("resolver br: {e:?}"))?;
    gen.builder.position_at_end(do_bb);
    resolve_with(gen, child_bits, state, value)?;
    if bump_unhandled_on_settle {
        bump_unhandled(gen, 1)?;
    }
    gen.builder
        .build_unconditional_branch(end_bb)
        .map_err(|e| anyhow!("resolver merge: {e:?}"))?;
    gen.builder.position_at_end(end_bb);
    let zero = gen.context.f64_type().const_float(0.0);
    gen.builder
        .build_return(Some(&zero))
        .map_err(|e| anyhow!("resolver ret: {e:?}"))?;
    if let Some(bb) = caller {
        gen.builder.position_at_end(bb);
    }
    Ok(())
}

/// Lower the executor to a closure value. Inline arrows/function
/// expressions get protocol-forced `(Func, Func)` params; named functions
/// must already match (annotate `(resolve: (v: number) => number, …)` or
/// use an inline executor).
fn lower_executor<'ctx>(
    gen: &mut Gen<'ctx>,
    e: &oxc_ast::ast::Expression<'_>,
) -> Result<PointerValue<'ctx>> {
    use oxc_ast::ast::Expression as E;
    match e {
        E::ArrowFunctionExpression(a) => {
            if a.params.items.len() != 2 {
                anyhow::bail!("Promise executor takes (resolve, reject)");
            }
            let (v, _) =
                gen.lower_arrow_forced(a, Some(vec![ValKind::Func, ValKind::Func]))?;
            match v {
                Val::Func(p) => Ok(p),
                _ => unreachable!("arrows yield closures"),
            }
        }
        E::FunctionExpression(f) => {
            if f.params.items.len() != 2 {
                anyhow::bail!("Promise executor takes (resolve, reject)");
            }
            let (v, _) =
                gen.lower_funexpr_forced(f, Some(vec![ValKind::Func, ValKind::Func]))?;
            match v {
                Val::Func(p) => Ok(p),
                _ => unreachable!("funexprs yield closures"),
            }
        }
        E::Identifier(id) => {
            let name = id.name.as_str();
            let qual = gen.resolve_fn(name).ok_or_else(|| {
                anyhow!("Promise executor `{name}` is not defined")
            })?;
            // Named executors must match the protocol statically.
            let kinds = gen.func_param_kinds.get(&qual).cloned().unwrap_or_default();
            if kinds != vec![ValKind::Func, ValKind::Func] {
                anyhow::bail!(
                    "Promise executor `{name}` must take (resolve, reject) functions (annotate params or use an inline executor)"
                );
            }
            if gen.func_arity.get(&qual).copied().unwrap_or(0) != 2 {
                anyhow::bail!("Promise executor `{name}` must take (resolve, reject)");
            }
            let v = gen.compile_expression(e)?;
            match v {
                Val::Func(p) => Ok(p),
                _ => anyhow::bail!("Promise executor `{name}` is not a function"),
            }
        }
        _ => anyhow::bail!("Promise executor must be a function (arrow, expression, or name)"),
    }
}
