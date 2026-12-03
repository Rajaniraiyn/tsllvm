//! Native lowering and code generation.

use tsllvm_backend::{NativeRequirements, Outputs, PhaseTimings, RUNTIME_TARGET};

use super::{BuildError, BuildOptions, BuildStage};

pub(super) fn compile(
    mlir: &str,
    runtime: &[u8],
    opts: &BuildOptions,
    separate_runtime: bool,
    outputs: Outputs<'_>,
    timings: Option<&mut PhaseTimings>,
) -> Result<NativeRequirements, BuildError> {
    let host_runtime = opts.sysroot.is_none()
        && opts.target.as_deref().unwrap_or(RUNTIME_TARGET) == RUNTIME_TARGET;
    let providers = tsllvm_backend::RuntimeBitcode {
        core: runtime,
        simdutf: if host_runtime {
            tsllvm_backend::SIMDUTF_BITCODE
        } else {
            &[]
        },
        temporal: if host_runtime {
            tsllvm_backend::TEMPORAL_BITCODE
        } else {
            &[]
        },
        fast_float: if host_runtime {
            tsllvm_backend::FAST_FLOAT_BITCODE
        } else {
            &[]
        },
    };
    let mut codegen = opts.codegen.clone();
    codegen.target = Some(opts.target.as_deref().unwrap_or(RUNTIME_TARGET).into());
    // A linker-only sysroot override selects the target C toolchain.
    // Other native link arguments can introduce application code.
    codegen.flush_native_stdio |= opts
        .link
        .inputs
        .iter()
        .any(|arg| !arg.starts_with("--sysroot="));
    codegen.separate_runtime = separate_runtime;
    codegen.library = opts.kind.is_library();
    codegen.sections |= codegen.separate_runtime;
    tsllvm_backend::compile_timed_with_providers(mlir, providers, &codegen, outputs, timings)
        .map_err(|error| BuildStage::Backend.error(error))
}
