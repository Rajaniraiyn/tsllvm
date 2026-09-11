//! AOT emission + optimization wrappers around Inkwell/LLVM.
//!
//! V0 keeps this thin on purpose:
//! - LLVM verification happens in codegen.
//! - Optimization level is carried on the `TargetMachine` (no legacy
//!   pass-manager calls, which were removed in newer LLVMs).
//! - OXC-side pruning (dead-code / type-stripping) is a documented
//!   future hook; TS types are already erased by parsing.

use anyhow::{anyhow, Result};
use inkwell::{
    targets::{
        CodeModel, FileType, InitializationConfig, RelocMode, Target, TargetMachine,
    },
    OptimizationLevel,
};

/// Default LLVM initialization (all targets / MC / asm printers).
pub fn init_llvm_all() {
    Target::initialize_all(&InitializationConfig::default());
}

/// Build a host `TargetMachine` for `opt` level.
pub fn host_machine(opt: OptimizationLevel) -> Result<TargetMachine> {
    init_llvm_all();
    let triple = TargetMachine::get_default_triple();
    let target = Target::from_triple(&triple)
        .map_err(|e| anyhow!("LLVM target for {triple}: {e:?}"))?;
    let cpu = TargetMachine::get_host_cpu_name().to_string();
    let features = TargetMachine::get_host_cpu_features().to_string();
    let machine = target
        .create_target_machine(
            &triple,
            &cpu,
            &features,
            opt,
            RelocMode::PIC,
            CodeModel::Default,
        )
        .ok_or_else(|| anyhow!("could not create LLVM target machine"))?;
    Ok(machine)
}

/// Emit an object file directly from a live module (preferred: no
/// IR-text round-trip, so no re-parse fragility).
pub fn emit_object_live(
    module: &inkwell::module::Module<'_>,
    obj_path: &str,
    opt: OptimizationLevel,
) -> Result<()> {
    let machine = host_machine(opt)?;
    machine
        .write_to_file(module, FileType::Object, obj_path.as_ref())
        .map_err(|e| anyhow!("write object {obj_path}: {e:?}"))?;
    Ok(())
}

/// Emit an object file for `module` IR text using a fresh context.
///
/// We re-parse the IR text with LLVM's own parser (`Module::parse_ir`)
/// so this helper works even when the caller only kept the IR string.
pub fn emit_object_from_ir(ir: &str, obj_path: &str, opt: OptimizationLevel) -> Result<()> {
    use inkwell::context::Context;
    use inkwell::memory_buffer::MemoryBuffer;

    // Trim trailing NULs/whitespace: `LLVMPrintModuleToString` output
    // through `to_string_lossy` can carry bytes the IR parser rejects
    // ("expected top-level entity" at EOF).
    let clean = format!("{}\n", ir.trim_matches('\0').trim_end());
    let context = Context::create();
    let buf = MemoryBuffer::create_from_memory_range(clean.as_bytes(), "tsllvm");
    let module = context
        .create_module_from_ir(buf)
        .map_err(|e| anyhow!("parse IR: {e:?}"))?;
    let machine = host_machine(opt)?;
    machine
        .write_to_file(&module, FileType::Object, obj_path.as_ref())
        .map_err(|e| anyhow!("write object {obj_path}: {e:?}"))?;
    Ok(())
}

/// Link `obj_path` into an executable at `exe_path` using `cc`.
/// The native runtime is already inlined as LLVM bitcode (no static lib,
/// no `-lm`), so this is just `cc obj -o exe` (libc is pulled implicitly).
pub fn link_executable(obj_path: &str, exe_path: &str) -> Result<()> {
    let status = std::process::Command::new("cc")
        .args([obj_path, "-o", exe_path])
        .status()
        .map_err(|e| anyhow!("spawn cc: {e}"))?;
    if !status.success() {
        anyhow::bail!("linking failed with status {status}");
    }
    Ok(())
}
