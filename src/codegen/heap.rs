//! Explicit heap seam (Zig-style: no hidden allocator).
//!
//! Every heap byte flows through [`ts_alloc`]. V0 uses arena semantics:
//! allocate, never free, bounds-check every access, trap on violation.
//! That is memory-safe (no UAF, no OOB) without any collector.
//!
//! The future `gc` collector intercepts this one helper (shadow-stack
//! roots + mark-sweep) without touching call sites.

use anyhow::{anyhow, Result};
use inkwell::values::{FunctionValue, IntValue, PointerValue};
use inkwell::{AddressSpace, IntPredicate};

use super::Gen;

/// Declared `ptr malloc(i64)` (libc). Emitted only when first used.
pub(crate) fn malloc_fn<'ctx>(gen: &mut Gen<'ctx>) -> FunctionValue<'ctx> {
    if let Some(f) = gen.module.get_function("malloc") {
        return f;
    }
    let ptr = gen.context.ptr_type(AddressSpace::default());
    let i64t = gen.context.i64_type();
    gen.module
        .add_function("malloc", ptr.fn_type(&[i64t.into()], false), None)
}

/// Declared `void llvm.trap()` (emits `ud2`/abort on violation).
pub(crate) fn trap_fn<'ctx>(gen: &mut Gen<'ctx>) -> FunctionValue<'ctx> {
    if let Some(f) = gen.module.get_function("llvm.trap") {
        return f;
    }
    let void = gen.context.void_type();
    gen.module.add_function("llvm.trap", void.fn_type(&[], false), None)
}

/// Allocate `size` bytes on the heap; traps on OOM. Returns opaque ptr.
pub(crate) fn ts_alloc<'ctx>(
    gen: &mut Gen<'ctx>,
    size: IntValue<'ctx>,
    name: &str,
) -> Result<PointerValue<'ctx>> {
    let malloc = malloc_fn(gen);
    let call = gen
        .builder
        .build_call(malloc, &[size.into()], name)
        .map_err(|e| anyhow!("malloc: {e:?}"))?;
    let ptr = match call.try_as_basic_value().basic() {
        Some(inkwell::values::BasicValueEnum::PointerValue(p)) => p,
        other => anyhow::bail!("malloc did not return ptr: {other:?}"),
    };
    // Null check → trap (explicit OOM, never silent null).
    let i64t = gen.context.i64_type();
    let addr = gen
        .builder
        .build_ptr_to_int(ptr, i64t, "alloc.addr")
        .map_err(|e| anyhow!("ptrtoint: {e:?}"))?;
    let ok = gen
        .builder
        .build_int_compare(IntPredicate::NE, addr, i64t.const_zero(), "alloc.ok")
        .map_err(|e| anyhow!("oom check: {e:?}"))?;
    trap_unless(gen, ok, "oom")?;
    gen.prune_notes.push(format!("heap alloc via ts_alloc ({name})"));
    Ok(ptr)
}

/// Trap on a null object reference (explicit nil-safety — a null
/// field reads as a diagnostic trap, never a segfault).
pub(crate) fn check_nonnull<'ctx>(
    gen: &mut Gen<'ctx>,
    ptr: PointerValue<'ctx>,
    what: &str,
) -> Result<()> {
    let i64t = gen.context.i64_type();
    let addr = gen
        .builder
        .build_ptr_to_int(ptr, i64t, "null.addr")
        .map_err(|e| anyhow!("ptrtoint: {e:?}"))?;
    let ok = gen
        .builder
        .build_int_compare(IntPredicate::NE, addr, i64t.const_zero(), "null.ok")
        .map_err(|e| anyhow!("null check: {e:?}"))?;
    trap_unless(gen, ok, what)?;
    Ok(())
}

/// If `ok` is false, trap; otherwise continue in a fresh block.
pub(crate) fn trap_unless<'ctx>(
    gen: &mut Gen<'ctx>,
    ok: IntValue<'ctx>,
    what: &str,
) -> Result<()> {
    let parent = gen.current_fn()?;
    let cont = gen.context.append_basic_block(parent, "chk.ok");
    let trap = gen.context.append_basic_block(parent, "chk.trap");
    gen.builder
        .build_conditional_branch(ok, cont, trap)
        .map_err(|e| anyhow!("{what} branch: {e:?}"))?;
    gen.builder.position_at_end(trap);
    trap_now(gen)?;
    gen.builder.position_at_end(cont);
    Ok(())
}

/// Unconditional trap (terminates the block).
pub(crate) fn trap_now<'ctx>(gen: &mut Gen<'ctx>) -> Result<()> {
    let t = trap_fn(gen);
    gen.builder
        .build_call(t, &[], "trap")
        .map_err(|e| anyhow!("trap: {e:?}"))?;
    gen.builder
        .build_unreachable()
        .map_err(|e| anyhow!("unreachable: {e:?}"))?;
    Ok(())
}
