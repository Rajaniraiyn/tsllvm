//! Timers: `setTimeout` / `clearTimeout` / `queueMicrotask`.
//!
//! Single-threaded cooperative model (no event-loop threads yet):
//! timers queue `{ deadline, fn, arg, arity, live }` slots; the end-of-
//! `main` drain sleeps until each deadline (libc `nanosleep`) and runs
//! due callbacks in deadline order. Microtasks queued by timer
//! callbacks drain between timers — so `setTimeout(f); log(1)` prints
//! `1` first, exactly like the spec's ordering.
//!
//! Callbacks must name top-level fns taking 0–1 numbers (closures
//! planned). Table holds 64 timers; exhaustion traps loudly.

use anyhow::{anyhow, Result};
use inkwell::values::{BasicValueEnum, FloatValue, IntValue, PointerValue};
use inkwell::{AddressSpace, FloatPredicate, IntPredicate};

use crate::codegen::{
    argument_to_expression, expect_num,
    promise::{callback_arg, call_user_fn, drain_microtasks, enqueue},
    Gen, Val,
};

/// Bare-function timer globals (`setTimeout`/`clearTimeout`/
/// `queueMicrotask`) dispatch directly from call sites — no registry
/// entry needed.

const TM_CAP: u64 = 64;

fn slot_array<'ctx>(
    gen: &mut Gen<'ctx>,
    name: &str,
    is_float: bool,
) -> PointerValue<'ctx> {
    if let Some(g) = gen.module.get_global(name) {
        return g.as_pointer_value();
    }
    let g = if is_float {
        let ty = gen.context.f64_type().array_type(TM_CAP as u32);
        let g = gen.module.add_global(ty, None, name);
        g.set_initializer(&ty.const_zero());
        g
    } else {
        let ty = gen.context.i64_type().array_type(TM_CAP as u32);
        let g = gen.module.add_global(ty, None, name);
        g.set_initializer(&ty.const_zero());
        g
    };
    g.as_pointer_value()
}

fn slot_at<'ctx>(
    gen: &Gen<'ctx>,
    arr: PointerValue<'ctx>,
    is_float: bool,
    idx: IntValue<'ctx>,
    what: &str,
) -> Result<PointerValue<'ctx>> {
    let ty: inkwell::types::BasicTypeEnum<'ctx> = if is_float {
        gen.context.f64_type().into()
    } else {
        gen.context.i64_type().into()
    };
    unsafe { gen.builder.build_in_bounds_gep(ty, arr, &[idx], what) }
        .map_err(|e| anyhow!("{what} gep: {e:?}"))
}

/// Milliseconds since an arbitrary monotonic point (libc clock_gettime).
fn now_ms<'ctx>(gen: &mut Gen<'ctx>) -> Result<FloatValue<'ctx>> {
    let i64t = gen.context.i64_type();
    let f64t = gen.context.f64_type();
    // struct { tv_sec: i64, tv_nsec: i64 }.
    let ts_ty = gen.context.struct_type(&[i64t.into(), i64t.into()], false);
    let ts = gen
        .builder
        .build_alloca(ts_ty, "now.ts")
        .map_err(|e| anyhow!("now alloca: {e:?}"))?;
    let clock_gettime = if let Some(f) = gen.module.get_function("clock_gettime") {
        f
    } else {
        let i32t = gen.context.i32_type();
        let ptr = gen.context.ptr_type(AddressSpace::default());
        gen.module.add_function(
            "clock_gettime",
            i32t.fn_type(&[i32t.into(), ptr.into()], false),
            None,
        )
    };
    gen.builder
        .build_call(
            clock_gettime,
            &[i32t_const(gen, 1).into(), ts.into()],
            "now.call",
        )
        .map_err(|e| anyhow!("clock_gettime: {e:?}"))?;
    let sec_p = gen
        .builder
        .build_struct_gep(ts_ty, ts, 0, "now.sec.p")
        .map_err(|e| anyhow!("now gep: {e:?}"))?;
    let nsec_p = gen
        .builder
        .build_struct_gep(ts_ty, ts, 1, "now.nsec.p")
        .map_err(|e| anyhow!("now gep: {e:?}"))?;
    let sec = load_i64(gen, sec_p, "now.sec")?;
    let nsec = load_i64(gen, nsec_p, "now.nsec")?;
    let sec_f = gen
        .builder
        .build_signed_int_to_float(sec, f64t, "now.sec.f")
        .map_err(|e| anyhow!("now cvt: {e:?}"))?;
    let nsec_f = gen
        .builder
        .build_signed_int_to_float(nsec, f64t, "now.nsec.f")
        .map_err(|e| anyhow!("now cvt: {e:?}"))?;
    let ms_s = gen
        .builder
        .build_float_mul(sec_f, f64t.const_float(1000.0), "now.ms.s")
        .map_err(|e| anyhow!("now mul: {e:?}"))?;
    let ms_ns = gen
        .builder
        .build_float_div(nsec_f, f64t.const_float(1e6), "now.ms.ns")
        .map_err(|e| anyhow!("now div: {e:?}"))?;
    gen.builder
        .build_float_add(ms_s, ms_ns, "now.ms")
        .map_err(|e| anyhow!("now add: {e:?}"))
}

fn i32t_const<'ctx>(gen: &Gen<'ctx>, v: u64) -> inkwell::values::IntValue<'ctx> {
    gen.context.i32_type().const_int(v, false)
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

/// Sleep `ms` (clamped ≥ 0) via libc nanosleep.
fn sleep_ms(gen: &mut Gen<'_>, ms: FloatValue<'_>) -> Result<()> {
    let i64t = gen.context.i64_type();
    let f64t = gen.context.f64_type();
    let zero = f64t.const_float(0.0);
    let neg = gen
        .builder
        .build_float_compare(FloatPredicate::OLT, ms, zero, "sleep.neg")
        .map_err(|e| anyhow!("sleep cmp: {e:?}"))?;
    let ms = gen
        .builder
        .build_select(neg, zero, ms, "sleep.ms")
        .map_err(|e| anyhow!("sleep select: {e:?}"))?;
    let ms = match ms {
        BasicValueEnum::FloatValue(v) => v,
        other => anyhow::bail!("sleep ms is not f64: {other:?}"),
    };
    // sec = trunc(ms / 1000); nsec = (ms - sec*1000) * 1e6.
    let per_k = f64t.const_float(1000.0);
    let div = gen
        .builder
        .build_float_div(ms, per_k, "sleep.div")
        .map_err(|e| anyhow!("sleep div: {e:?}"))?;
    let sec_i = gen
        .builder
        .build_float_to_signed_int(div, i64t, "sleep.sec")
        .map_err(|e| anyhow!("sleep cvt: {e:?}"))?;
    let sec_f = gen
        .builder
        .build_signed_int_to_float(sec_i, f64t, "sleep.sec.f")
        .map_err(|e| anyhow!("sleep cvt: {e:?}"))?;
    let sec_ms = gen
        .builder
        .build_float_mul(sec_f, per_k, "sleep.sec.ms")
        .map_err(|e| anyhow!("sleep mul: {e:?}"))?;
    let rem = gen
        .builder
        .build_float_sub(ms, sec_ms, "sleep.rem")
        .map_err(|e| anyhow!("sleep sub: {e:?}"))?;
    let nsec_f = gen
        .builder
        .build_float_mul(rem, f64t.const_float(1e6), "sleep.nsec.f")
        .map_err(|e| anyhow!("sleep mul: {e:?}"))?;
    let nsec_i = gen
        .builder
        .build_float_to_signed_int(nsec_f, i64t, "sleep.nsec")
        .map_err(|e| anyhow!("sleep cvt: {e:?}"))?;
    let ts_ty = gen.context.struct_type(&[i64t.into(), i64t.into()], false);
    let ts = gen
        .builder
        .build_alloca(ts_ty, "sleep.ts")
        .map_err(|e| anyhow!("sleep alloca: {e:?}"))?;
    let sec_p = gen
        .builder
        .build_struct_gep(ts_ty, ts, 0, "sleep.sec.p")
        .map_err(|e| anyhow!("sleep gep: {e:?}"))?;
    let nsec_p = gen
        .builder
        .build_struct_gep(ts_ty, ts, 1, "sleep.nsec.p")
        .map_err(|e| anyhow!("sleep gep: {e:?}"))?;
    gen.builder
        .build_store(sec_p, sec_i)
        .map_err(|e| anyhow!("sleep store: {e:?}"))?;
    gen.builder
        .build_store(nsec_p, nsec_i)
        .map_err(|e| anyhow!("sleep store: {e:?}"))?;
    let nanosleep = if let Some(f) = gen.module.get_function("nanosleep") {
        f
    } else {
        let i32t = gen.context.i32_type();
        let ptr = gen.context.ptr_type(AddressSpace::default());
        gen.module.add_function(
            "nanosleep",
            i32t.fn_type(&[ptr.into(), ptr.into()], false),
            None,
        )
    };
    let null = gen.context.ptr_type(AddressSpace::default()).const_null();
    gen.builder
        .build_call(nanosleep, &[ts.into(), null.into()], "sleep.call")
        .map_err(|e| anyhow!("nanosleep: {e:?}"))?;
    Ok(())
}

/// Drain timers in deadline order at end of `main`. Called from the
/// bundle epilogue (not a user-visible global).
pub(crate) fn drain_timers(gen: &mut Gen<'_>) -> Result<()> {
    let i64t = gen.context.i64_type();
    let deadlines = slot_array(gen, "__ts_tm_deadline", true);
    let fns = slot_array(gen, "__ts_tm_fn", false);
    let args = slot_array(gen, "__ts_tm_arg", true);
    let arities = slot_array(gen, "__ts_tm_arity", false);
    let envs = slot_array(gen, "__ts_tm_env", false);
    let lives = slot_array(gen, "__ts_tm_live", false);
    let parent = gen.current_fn()?;
    let scan_bb = gen.context.append_basic_block(parent, "timers.scan");
    let run_bb = gen.context.append_basic_block(parent, "timers.run");
    let exit_bb = gen.context.append_basic_block(parent, "timers.exit");
    gen.builder
        .build_unconditional_branch(scan_bb)
        .map_err(|e| anyhow!("timers entry: {e:?}"))?;

    // Scan: earliest live deadline + its slot (linear, 64 slots).
    gen.builder.position_at_end(scan_bb);
    let best_t = gen.alloca_entry("timers.best.t")?;
    let best_i = gen.alloca_entry("timers.best.i")?;
    let inf = gen.context.f64_type().const_float(f64::INFINITY);
    gen.builder
        .build_store(best_t, inf)
        .map_err(|e| anyhow!("timers store: {e:?}"))?;
    gen.builder
        .build_store(best_i, i64t.const_int(!0, true))
        .map_err(|e| anyhow!("timers store: {e:?}"))?;
    // NOTE: allocas in a loop-emitted region execute once per call —
    // the scan below is itself a loop; unroll manually via index loop.
    let sh = gen.context.append_basic_block(parent, "timers.scan.h");
    let sb = gen.context.append_basic_block(parent, "timers.scan.b");
    let se = gen.context.append_basic_block(parent, "timers.scan.e");
    gen.builder
        .build_unconditional_branch(sh)
        .map_err(|e| anyhow!("timers scan: {e:?}"))?;
    gen.builder.position_at_end(sh);
    let sph = gen
        .builder
        .build_phi(i64t, "timers.si.phi")
        .map_err(|e| anyhow!("timers phi: {e:?}"))?;
    // Entry predecessor: current block (scan_bb region start).
    let scan_pre = scan_bb;
    sph.add_incoming(&[(&i64t.const_zero(), scan_pre)]);
    let cur_si = match sph.as_basic_value() {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("scan counter is not i64: {other:?}"),
    };
    let s_more = gen
        .builder
        .build_int_compare(
            IntPredicate::ULT,
            cur_si,
            i64t.const_int(TM_CAP, false),
            "timers.s.more",
        )
        .map_err(|e| anyhow!("timers cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(s_more, sb, se)
        .map_err(|e| anyhow!("timers br: {e:?}"))?;
    gen.builder.position_at_end(sb);
    let live_p = slot_at(gen, lives, false, cur_si, "timers.live.p")?;
    let live = load_i64(gen, live_p, "timers.live")?;
    let is_live = gen
        .builder
        .build_int_compare(
            IntPredicate::NE,
            live,
            i64t.const_zero(),
            "timers.islive",
        )
        .map_err(|e| anyhow!("timers cmp: {e:?}"))?;
    let consider_bb = gen.context.append_basic_block(parent, "timers.consider");
    let next_bb = gen.context.append_basic_block(parent, "timers.next");
    gen.builder
        .build_conditional_branch(is_live, consider_bb, next_bb)
        .map_err(|e| anyhow!("timers br: {e:?}"))?;
    gen.builder.position_at_end(consider_bb);
    let dl_p = slot_at(gen, deadlines, true, cur_si, "timers.dl.p")?;
    let dl = match gen
        .builder
        .build_load(gen.context.f64_type(), dl_p, "timers.dl")
        .map_err(|e| anyhow!("timers load: {e:?}"))?
    {
        BasicValueEnum::FloatValue(v) => v,
        other => anyhow::bail!("deadline is not f64: {other:?}"),
    };
    let cur_best = match gen
        .builder
        .build_load(gen.context.f64_type(), best_t, "timers.best")
        .map_err(|e| anyhow!("timers load: {e:?}"))?
    {
        BasicValueEnum::FloatValue(v) => v,
        other => anyhow::bail!("best is not f64: {other:?}"),
    };
    let earlier = gen
        .builder
        .build_float_compare(FloatPredicate::OLT, dl, cur_best, "timers.earlier")
        .map_err(|e| anyhow!("timers cmp: {e:?}"))?;
    let upd_bb = gen.context.append_basic_block(parent, "timers.upd");
    gen.builder
        .build_conditional_branch(earlier, upd_bb, next_bb)
        .map_err(|e| anyhow!("timers br: {e:?}"))?;
    gen.builder.position_at_end(upd_bb);
    gen.builder
        .build_store(best_t, dl)
        .map_err(|e| anyhow!("timers store: {e:?}"))?;
    gen.builder
        .build_store(best_i, cur_si)
        .map_err(|e| anyhow!("timers store: {e:?}"))?;
    gen.builder
        .build_unconditional_branch(next_bb)
        .map_err(|e| anyhow!("timers next: {e:?}"))?;
    gen.builder.position_at_end(next_bb);
    let si_next = gen
        .builder
        .build_int_add(cur_si, i64t.const_int(1, false), "timers.si.next")
        .map_err(|e| anyhow!("timers inc: {e:?}"))?;
    sph.add_incoming(&[(&si_next, next_bb)]);
    gen.builder
        .build_unconditional_branch(sh)
        .map_err(|e| anyhow!("timers back: {e:?}"))?;
    gen.builder.position_at_end(se);
    // Fire earliest (if any): sleep until deadline, run, clear, repeat.
    let best_v = match gen
        .builder
        .build_load(gen.context.f64_type(), best_t, "timers.best.v")
        .map_err(|e| anyhow!("timers load: {e:?}"))?
    {
        BasicValueEnum::FloatValue(v) => v,
        other => anyhow::bail!("best is not f64: {other:?}"),
    };
    let best_idx = load_i64(gen, best_i, "timers.best.i")?;
    let found = gen
        .builder
        .build_float_compare(
            FloatPredicate::OLT,
            best_v,
            gen.context.f64_type().const_float(f64::INFINITY),
            "timers.found",
        )
        .map_err(|e| anyhow!("timers cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(found, run_bb, exit_bb)
        .map_err(|e| anyhow!("timers br: {e:?}"))?;
    gen.builder.position_at_end(run_bb);
    let now = now_ms(gen)?;
    let wait = gen
        .builder
        .build_float_sub(best_v, now, "timers.wait")
        .map_err(|e| anyhow!("timers sub: {e:?}"))?;
    sleep_ms(gen, wait)?;
    let fn_p = slot_at(gen, fns, false, best_idx, "timers.fn.p")?;
    let fn_addr = load_i64(gen, fn_p, "timers.fn")?;
    let arg_p = slot_at(gen, args, true, best_idx, "timers.arg.p")?;
    let targ = match gen
        .builder
        .build_load(gen.context.f64_type(), arg_p, "timers.arg")
        .map_err(|e| anyhow!("timers load: {e:?}"))?
    {
        BasicValueEnum::FloatValue(v) => v,
        other => anyhow::bail!("timer arg is not f64: {other:?}"),
    };
    let ar_p = slot_at(gen, arities, false, best_idx, "timers.ar.p")?;
    let tarity = load_i64(gen, ar_p, "timers.arity")?;
    let env_p = slot_at(gen, envs, false, best_idx, "timers.env.p")?;
    let env_bits = load_i64(gen, env_p, "timers.env")?;
    let tenv = gen
        .builder
        .build_int_to_ptr(
            env_bits,
            gen.context.ptr_type(AddressSpace::default()),
            "timers.env.p",
        )
        .map_err(|e| anyhow!("inttoptr: {e:?}"))?;
    call_user_fn(gen, fn_addr, tarity, targ, tenv, "timers.run")?;
    let live_p = slot_at(gen, lives, false, best_idx, "timers.live.p")?;
    gen.builder
        .build_store(live_p, i64t.const_zero())
        .map_err(|e| anyhow!("timers clear: {e:?}"))?;
    // Timer callbacks may queue microtasks — drain before rescanning.
    drain_microtasks(gen)?;
    gen.builder
        .build_unconditional_branch(scan_bb)
        .map_err(|e| anyhow!("timers rescan: {e:?}"))?;
    gen.builder.position_at_end(exit_bb);
    Ok(())
}


/// `setTimeout(cb, ms?)` → timer id (slot index + 1).
pub(crate) fn lower_set_timeout<'ctx>(
    gen: &mut Gen<'ctx>,
    args: &[oxc_ast::ast::Argument<'_>],
) -> Result<Val<'ctx>> {
    if args.is_empty() || args.len() > 2 {
        anyhow::bail!("setTimeout(cb, ms?) takes 1–2 arguments");
    }
    let cb_e = argument_to_expression(&args[0])?;
    let (fn_addr, fn_env, arity) =
        callback_arg(gen, cb_e, "setTimeout")?;
    let ms = if args.len() == 2 {
        let e = argument_to_expression(&args[1])?;
        expect_num(gen.compile_expression(e)?, "setTimeout delay")?
    } else {
        gen.context.f64_type().const_float(0.0)
    };
    let i64t = gen.context.i64_type();
    let deadlines = slot_array(gen, "__ts_tm_deadline", true);
    let fns = slot_array(gen, "__ts_tm_fn", false);
    let targs = slot_array(gen, "__ts_tm_arg", true);
    let arities = slot_array(gen, "__ts_tm_arity", false);
    let envs = slot_array(gen, "__ts_tm_env", false);
    let lives = slot_array(gen, "__ts_tm_live", false);
    // Claim the first dead slot (linear scan, 64 slots).
    let parent = gen.current_fn()?;
    let pre = gen.builder.get_insert_block().expect("in block");
    let header = gen.context.append_basic_block(parent, "tm.claim.h");
    let body = gen.context.append_basic_block(parent, "tm.claim.b");
    let exit = gen.context.append_basic_block(parent, "tm.claim.e");
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("timer claim: {e:?}"))?;
    gen.builder.position_at_end(header);
    let phi = gen
        .builder
        .build_phi(i64t, "tm.claim.i")
        .map_err(|e| anyhow!("timer phi: {e:?}"))?;
    phi.add_incoming(&[(&i64t.const_zero(), pre)]);
    let ci = match phi.as_basic_value() {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("timer counter is not i64: {other:?}"),
    };
    let more = gen
        .builder
        .build_int_compare(
            IntPredicate::ULT,
            ci,
            i64t.const_int(TM_CAP, false),
            "tm.claim.more",
        )
        .map_err(|e| anyhow!("timer cmp: {e:?}"))?;
    gen.builder
        .build_conditional_branch(more, body, exit)
        .map_err(|e| anyhow!("timer br: {e:?}"))?;
    gen.builder.position_at_end(body);
    let live_p = slot_at(gen, lives, false, ci, "tm.live.p")?;
    let live = load_i64(gen, live_p, "tm.live")?;
    let dead = gen
        .builder
        .build_int_compare(IntPredicate::EQ, live, i64t.const_zero(), "tm.dead")
        .map_err(|e| anyhow!("timer cmp: {e:?}"))?;
    let found_bb = gen.context.append_basic_block(parent, "tm.found");
    let next_bb = gen.context.append_basic_block(parent, "tm.next");
    gen.builder
        .build_conditional_branch(dead, found_bb, next_bb)
        .map_err(|e| anyhow!("timer br: {e:?}"))?;
    gen.builder.position_at_end(next_bb);
    let inc = gen
        .builder
        .build_int_add(ci, i64t.const_int(1, false), "tm.inc")
        .map_err(|e| anyhow!("timer inc: {e:?}"))?;
    phi.add_incoming(&[(&inc, next_bb)]);
    gen.builder
        .build_unconditional_branch(header)
        .map_err(|e| anyhow!("timer back: {e:?}"))?;
    // No free slot: loud trap (spec would GC timer handles; fixed table).
    gen.builder.position_at_end(exit);
    crate::codegen::heap::trap_now(gen)?;
    // Found: fill the slot. (Unreachable after the trap above on the
    // miss path — but verification needs the block terminated; the trap
    // block never returns, so `found` dominates correctly.)
    gen.builder.position_at_end(found_bb);
    let now = now_ms(gen)?;
    let deadline = gen
        .builder
        .build_float_add(now, ms, "tm.deadline")
        .map_err(|e| anyhow!("timer add: {e:?}"))?;
    let dl_p = slot_at(gen, deadlines, true, ci, "tm.dl.p")?;
    gen.builder
        .build_store(dl_p, deadline)
        .map_err(|e| anyhow!("timer store: {e:?}"))?;
    let fn_p = slot_at(gen, fns, false, ci, "tm.fn.p")?;
    gen.builder
        .build_store(fn_p, fn_addr)
        .map_err(|e| anyhow!("timer store: {e:?}"))?;
    let arg_p = slot_at(gen, targs, true, ci, "tm.arg.p")?;
    gen.builder
        .build_store(arg_p, gen.context.f64_type().const_float(0.0))
        .map_err(|e| anyhow!("timer store: {e:?}"))?;
    let ar_p = slot_at(gen, arities, false, ci, "tm.ar.p")?;
    gen.builder
        .build_store(ar_p, i64t.const_int(arity, false))
        .map_err(|e| anyhow!("timer store: {e:?}"))?;
    let env_p = slot_at(gen, envs, false, ci, "tm.env.p")?;
    gen.builder
        .build_store(env_p, fn_env)
        .map_err(|e| anyhow!("timer store: {e:?}"))?;
    gen.builder
        .build_store(live_p, i64t.const_int(1, false))
        .map_err(|e| anyhow!("timer store: {e:?}"))?;
    // Timer id = slot + 1 (0 is never a valid id).
    let id = gen
        .builder
        .build_int_add(ci, i64t.const_int(1, false), "tm.id")
        .map_err(|e| anyhow!("timer id: {e:?}"))?;
    let idf = gen
        .builder
        .build_unsigned_int_to_float(id, gen.context.f64_type(), "tm.id.f")
        .map_err(|e| anyhow!("timer cvt: {e:?}"))?;
    Ok(Val::Num(idf))
}

/// `clearTimeout(id)` — no-op when out of range (spec).
pub(crate) fn lower_clear_timeout<'ctx>(
    gen: &mut Gen<'ctx>,
    args: &[oxc_ast::ast::Argument<'_>],
) -> Result<Val<'ctx>> {
    if args.len() != 1 {
        anyhow::bail!("clearTimeout(id) takes 1 argument");
    }
    let e = argument_to_expression(&args[0])?;
    let idf = expect_num(gen.compile_expression(e)?, "clearTimeout")?;
    let i64t = gen.context.i64_type();
    let id = gen
        .builder
        .build_float_to_unsigned_int(idf, i64t, "tm.clear.id")
        .map_err(|e| anyhow!("clearTimeout: {e:?}"))?;
    let idx = gen
        .builder
        .build_int_sub(id, i64t.const_int(1, false), "tm.clear.idx")
        .map_err(|e| anyhow!("clearTimeout: {e:?}"))?;
    let in_range = gen
        .builder
        .build_int_compare(
            IntPredicate::ULT,
            idx,
            i64t.const_int(TM_CAP, false),
            "tm.clear.ok",
        )
        .map_err(|e| anyhow!("clearTimeout: {e:?}"))?;
    let parent = gen.current_fn()?;
    let clear_bb = gen.context.append_basic_block(parent, "tm.clear");
    let done_bb = gen.context.append_basic_block(parent, "tm.clear.done");
    gen.builder
        .build_conditional_branch(in_range, clear_bb, done_bb)
        .map_err(|e| anyhow!("clearTimeout br: {e:?}"))?;
    gen.builder.position_at_end(clear_bb);
    let lives = slot_array(gen, "__ts_tm_live", false);
    let live_p = slot_at(gen, lives, false, idx, "tm.clear.p")?;
    gen.builder
        .build_store(live_p, i64t.const_zero())
        .map_err(|e| anyhow!("clearTimeout store: {e:?}"))?;
    gen.builder
        .build_unconditional_branch(done_bb)
        .map_err(|e| anyhow!("clearTimeout done: {e:?}"))?;
    gen.builder.position_at_end(done_bb);
    Ok(Val::Num(gen.const_f64(0.0)))
}

/// `queueMicrotask(cb)` — direct microtask enqueue.
pub(crate) fn lower_queue_microtask<'ctx>(
    gen: &mut Gen<'ctx>,
    args: &[oxc_ast::ast::Argument<'_>],
) -> Result<Val<'ctx>> {
    if args.len() != 1 {
        anyhow::bail!("queueMicrotask(cb) takes 1 argument");
    }
    let e = argument_to_expression(&args[0])?;
    let (fn_addr, fn_env, arity) =
        callback_arg(gen, e, "queueMicrotask")?;
    let zero = gen.context.f64_type().const_float(0.0);
    let zero_i = gen.context.i64_type().const_zero();
    enqueue(gen, 0, fn_addr, zero, zero_i, arity, fn_env)?;
    Ok(Val::Num(zero))
}
