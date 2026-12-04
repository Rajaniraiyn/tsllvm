//! Safe wrappers over tsllvm's C++ backend (MLIR + LLVM, linked in-process).
#![allow(unsafe_code)]

use std::ffi::{CStr, CString, c_char, c_int};
use std::path::Path;
use std::ptr::null;
use std::sync::Mutex;

// Supplies the static libzstd that LLVM's archives reference.
#[cfg(feature = "static-llvm")]
use zstd_sys as _;

/// Linked runtime bitcode for the host target.
pub static RUNTIME_BITCODE: &[u8] =
    include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_rt_nanbox.bc"));
static JSC_RUNTIME_BITCODE: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_rt_jsc.bc"));
pub mod runtime_clang;

pub static SIMDUTF_BITCODE: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_simdutf.bc"));
pub static FAST_FLOAT_BITCODE: &[u8] =
    include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_decimal.bc"));

pub static TEMPORAL_BITCODE: &[u8] =
    include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_temporal.bc"));

pub const RUNTIME_SOURCES: &[(&str, &[u8])] =
    include!(concat!(env!("OUT_DIR"), "/runtime_sources.rs"));
pub const LLVM_MAJOR: &str = env!("TSLLVM_LLVM_MAJOR");
pub const RUNTIME_TARGET: &str = env!("TSLLVM_RUNTIME_TARGET");

#[derive(Clone, Copy, Debug, Default)]
#[repr(u32)]
pub enum OptLevel {
    O0,
    O1,
    #[default]
    O2,
    O3,
    Os,
    Oz,
}

#[derive(Clone, Copy, Debug, Default)]
pub enum ValueEncoding {
    #[default]
    Nanbox,
    Jsc,
}

impl ValueEncoding {
    pub fn runtime(self) -> &'static [u8] {
        match self {
            Self::Nanbox => RUNTIME_BITCODE,
            Self::Jsc => JSC_RUNTIME_BITCODE,
        }
    }
}

pub fn normalization_object() -> Option<&'static [u8]> {
    #[cfg(target_os = "linux")]
    {
        Some(include_bytes!(concat!(
            env!("OUT_DIR"),
            "/tsllvm_normalize.o"
        )))
    }
    #[cfg(not(target_os = "linux"))]
    {
        None
    }
}

#[cfg(target_os = "linux")]
pub fn runtime_object(encoding: ValueEncoding) -> &'static [u8] {
    match encoding {
        ValueEncoding::Nanbox => include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_rt_nanbox.o")),
        ValueEncoding::Jsc => include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_rt_jsc.o")),
    }
}

/// The precompiled runtime with the Temporal adapter and provider, or empty
/// when the compiler was built without the provider.
#[cfg(target_os = "linux")]
pub fn temporal_runtime_object(encoding: ValueEncoding) -> &'static [u8] {
    match encoding {
        ValueEncoding::Nanbox => {
            include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_rt_nanbox_temporal.o"))
        }
        ValueEncoding::Jsc => {
            include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_rt_jsc_temporal.o"))
        }
    }
}

impl std::str::FromStr for ValueEncoding {
    type Err = String;

    fn from_str(value: &str) -> Result<Self, Self::Err> {
        match value {
            "nanbox" => Ok(Self::Nanbox),
            "jsc" => Ok(Self::Jsc),
            _ => Err(format!(
                "unknown value encoding: {value} (expected nanbox or jsc)"
            )),
        }
    }
}

#[derive(Clone, Copy, Debug, Default)]
pub enum DebugInfo {
    #[default]
    None,
    LineTables,
    Full,
}

#[derive(Clone, Default)]
pub struct CompileOptions {
    pub optimization: OptLevel,
    pub debug_info: DebugInfo,
    pub value_encoding: ValueEncoding,
    pub pipeline: Option<String>,
    pub target: Option<String>,
    pub target_cpu: Option<String>,
    pub target_features: Option<String>,
    pub relocation_model: Option<String>,
    pub code_model: Option<String>,
    /// Ordered arguments to LLVM's process-wide command-line registry.
    pub arguments: Vec<String>,
    pub verbose: bool,
    pub print_passes: bool,
    /// Report what LLVM did to each runtime call site (`--print specialization`).
    pub print_specialization: bool,
    pub time_passes: bool,
    pub sections: bool,
    pub keep_builtins: bool,
    pub disable_stable_own_data: bool,
    pub check_llvm_facts: bool,
    pub hot_cold_splitting: bool,
    /// Native link inputs may write to C stdio in their constructors.
    pub flush_native_stdio: bool,
    /// Emit an object to be linked against a matching precompiled runtime.
    pub separate_runtime: bool,
    /// Root C exports instead of the executable entry point.
    pub library: bool,
}

#[derive(Default)]
pub struct Outputs<'a> {
    pub lowered_mlir: Option<&'a Path>,
    pub llvm_ir: Option<&'a Path>,
    pub bitcode: Option<&'a Path>,
    pub assembly: Option<&'a Path>,
    pub object: Option<&'a Path>,
}

include!(concat!(env!("OUT_DIR"), "/backend_abi.rs"));

unsafe extern "C" {
    fn tsllvm_compile(
        mlir: *const c_char,
        mlir_len: usize,
        runtime: *const c_char,
        runtime_len: usize,
        simdutf: *const c_char,
        simdutf_len: usize,
        decimal: *const c_char,
        decimal_len: usize,
        temporal: *const c_char,
        temporal_len: usize,
        options: *const CompileOptionsV1,
        timings: *mut PhaseTimings,
        requirements: *mut u32,
        error: *mut *mut c_char,
    ) -> c_int;
    fn tsllvm_link_runtime(
        units: *const *const c_char,
        count: usize,
        output: *const c_char,
        error: *mut *mut c_char,
    ) -> c_int;
    fn tsllvm_free(p: *mut c_char);
    fn tsllvm_opt_main(argc: c_int, argv: *mut *mut c_char) -> c_int;
}

#[derive(PartialEq)]
enum BackendMode {
    Unused,
    Compile,
    Opt,
}

static BACKEND_MODE: Mutex<BackendMode> = Mutex::new(BackendMode::Unused);

fn cstr(bytes: &[u8]) -> Result<CString, String> {
    CString::new(bytes).map_err(|_| "backend argument contains a NUL byte".into())
}

fn ptr(s: &Option<CString>) -> *const c_char {
    s.as_ref().map_or(null(), |s| s.as_ptr())
}

/// Link independently compiled units for one foreign runtime and write the result.
pub fn link_runtime(units: &[impl AsRef<Path>], output: &Path) -> Result<(), String> {
    let units = units
        .iter()
        .map(|unit| cstr(unit.as_ref().as_os_str().as_encoded_bytes()))
        .collect::<Result<Vec<_>, _>>()?;
    let paths: Vec<_> = units.iter().map(|unit| unit.as_ptr()).collect();
    let output = cstr(output.as_os_str().as_encoded_bytes())?;
    let mut error = std::ptr::null_mut();
    // SAFETY: the array and its NUL-terminated paths outlive the call.
    let result =
        unsafe { tsllvm_link_runtime(paths.as_ptr(), paths.len(), output.as_ptr(), &mut error) };
    if result == 0 {
        Ok(())
    } else {
        Err(take_backend_error(error, "runtime bitcode link failed"))
    }
}

fn take_backend_error(error: *mut c_char, fallback: &str) -> String {
    if error.is_null() {
        return fallback.into();
    }
    // SAFETY: the backend returns an owned, NUL-terminated error message.
    let message = unsafe { CStr::from_ptr(error) }
        .to_string_lossy()
        .into_owned();
    unsafe { tsllvm_free(error) };
    message
}

/// Lower MLIR and write the requested artifacts. LLVM emission requires
/// runtime bitcode for the intended target.
pub fn compile(
    mlir: &str,
    runtime: &[u8],
    opts: &CompileOptions,
    outputs: Outputs<'_>,
) -> Result<(), String> {
    compile_timed(mlir, (runtime, SIMDUTF_BITCODE), opts, outputs, None).map(|_| ())
}

pub fn compile_timed(
    mlir: &str,
    runtime: (&[u8], &[u8]),
    opts: &CompileOptions,
    outputs: Outputs<'_>,
    timings: Option<&mut PhaseTimings>,
) -> Result<NativeRequirements, String> {
    let host_decimal = !opts.separate_runtime
        && opts
            .target
            .as_deref()
            .is_none_or(|target| target == RUNTIME_TARGET);
    compile_timed_with_providers(
        mlir,
        RuntimeBitcode {
            core: runtime.0,
            simdutf: runtime.1,
            temporal: &[],
            fast_float: if host_decimal {
                FAST_FLOAT_BITCODE
            } else {
                &[]
            },
        },
        opts,
        outputs,
        timings,
    )
}

pub struct RuntimeBitcode<'a> {
    pub core: &'a [u8],
    pub simdutf: &'a [u8],
    pub fast_float: &'a [u8],
    pub temporal: &'a [u8],
}

pub fn compile_timed_with_providers(
    mlir: &str,
    runtime: RuntimeBitcode<'_>,
    opts: &CompileOptions,
    outputs: Outputs<'_>,
    timings: Option<&mut PhaseTimings>,
) -> Result<NativeRequirements, String> {
    let [
        pipeline,
        target,
        cpu,
        features,
        relocation_model,
        code_model,
    ] = [
        &opts.pipeline,
        &opts.target,
        &opts.target_cpu,
        &opts.target_features,
        &opts.relocation_model,
        &opts.code_model,
    ]
    .map(|s| s.as_deref().map(|s| cstr(s.as_bytes())).transpose());
    let (pipeline, target, cpu, features, relocation_model, code_model) = (
        pipeline?,
        target?,
        cpu?,
        features?,
        relocation_model?,
        code_model?,
    );
    let [lowered_mlir, llvm_ir, bitcode, assembly, object] = [
        outputs.lowered_mlir,
        outputs.llvm_ir,
        outputs.bitcode,
        outputs.assembly,
        outputs.object,
    ]
    .map(|p| {
        p.map(|p| cstr(p.as_os_str().as_encoded_bytes()))
            .transpose()
    });
    let (lowered_mlir, llvm_ir, bitcode, assembly, object) =
        (lowered_mlir?, llvm_ir?, bitcode?, assembly?, object?);
    let arguments = opts
        .arguments
        .iter()
        .map(|s| cstr(s.as_bytes()))
        .collect::<Result<Vec<_>, _>>()?;
    let argv: Vec<_> = arguments.iter().map(|s| s.as_ptr()).collect();

    let options = CompileOptionsV1 {
        version: 1,
        flags: [
            (opts.verbose, flag::Verbose),
            (opts.print_passes, flag::PrintPasses),
            (opts.print_specialization, flag::PrintSpecialization),
            (opts.time_passes, flag::TimePasses),
            (opts.sections, flag::Sections),
            (
                matches!(opts.value_encoding, ValueEncoding::Jsc),
                flag::JscEncoding,
            ),
            (opts.flush_native_stdio, flag::FlushNativeStdio),
            (opts.keep_builtins, flag::KeepBuiltins),
            (opts.separate_runtime, flag::SeparateRuntime),
            (opts.disable_stable_own_data, flag::DisableStableOwnData),
            (opts.check_llvm_facts, flag::CheckLlvmFacts),
            (opts.library, flag::Library),
            (opts.hot_cold_splitting, flag::HotColdSplitting),
            (
                matches!(opts.debug_info, DebugInfo::LineTables),
                flag::DebugLineTables,
            ),
            (matches!(opts.debug_info, DebugInfo::Full), flag::DebugFull),
        ]
        .into_iter()
        .filter_map(|(set, bit)| set.then_some(bit))
        .fold(0, |flags, bit| flags | bit),
        optLevel: opts.optimization as u32,
        pipeline: ptr(&pipeline),
        target: ptr(&target),
        cpu: ptr(&cpu),
        features: ptr(&features),
        relocationModel: ptr(&relocation_model),
        codeModel: ptr(&code_model),
        arguments: argv.as_ptr(),
        argumentCount: argv.len(),
        loweredMLIR: ptr(&lowered_mlir),
        llvmIR: ptr(&llvm_ir),
        bitcode: ptr(&bitcode),
        assembly: ptr(&assembly),
        object: ptr(&object),
    };
    let mut mode = BACKEND_MODE.lock().map_err(|e| e.to_string())?;
    if *mode == BackendMode::Opt {
        return Err("tsllvm-opt already used LLVM command-line options in this process".into());
    }
    *mode = BackendMode::Compile;
    let mut requirements = 0;
    let mut error: *mut c_char = std::ptr::null_mut();
    // SAFETY: pointers remain live through the call. The lock also keeps
    // tsllvm-opt and other compilations from mutating LLVM globals concurrently.
    let rc = unsafe {
        tsllvm_compile(
            mlir.as_ptr().cast(),
            mlir.len(),
            runtime.core.as_ptr().cast(),
            runtime.core.len(),
            runtime.simdutf.as_ptr().cast(),
            runtime.simdutf.len(),
            runtime.fast_float.as_ptr().cast(),
            runtime.fast_float.len(),
            runtime.temporal.as_ptr().cast(),
            runtime.temporal.len(),
            &options,
            timings.map_or(std::ptr::null_mut(), std::ptr::from_mut),
            &mut requirements,
            &mut error,
        )
    };
    if rc == 0 {
        return Ok(NativeRequirements::from_bits(requirements));
    }
    Err(take_backend_error(error, "code generation failed"))
}

/// Lower `dyn` MLIR text to a native object file for the host.
pub fn compile_to_object(
    mlir: &str,
    opt_level: u8,
    out_object: &Path,
    dump_llvm: Option<&Path>,
) -> Result<(), String> {
    compile_to_object_with_encoding(
        mlir,
        opt_level,
        ValueEncoding::default(),
        out_object,
        dump_llvm,
    )
}

/// Lower MLIR and link the host runtime matching the selected value encoding.
pub fn compile_to_object_with_encoding(
    mlir: &str,
    opt_level: u8,
    encoding: ValueEncoding,
    out_object: &Path,
    dump_llvm: Option<&Path>,
) -> Result<(), String> {
    let optimization = match opt_level {
        0 => OptLevel::O0,
        1 => OptLevel::O1,
        2 => OptLevel::O2,
        _ => OptLevel::O3,
    };
    compile(
        mlir,
        encoding.runtime(),
        &CompileOptions {
            optimization,
            value_encoding: encoding,
            ..Default::default()
        },
        Outputs {
            llvm_ir: dump_llvm,
            object: Some(out_object),
            ..Default::default()
        },
    )
}

/// Run `mlir-opt` with tsllvm's dialects and passes (for FileCheck tests).
pub fn opt_main(args: impl IntoIterator<Item = String>) -> i32 {
    let args: Vec<CString> = args
        .into_iter()
        .map(|a| CString::new(a).expect("argument without NUL"))
        .collect();
    let mut argv: Vec<*mut c_char> = args.iter().map(|a| a.as_ptr().cast_mut()).collect();
    argv.push(std::ptr::null_mut());
    let mut mode = BACKEND_MODE.lock().expect("backend lock");
    if *mode != BackendMode::Unused {
        eprintln!("the backend has already used LLVM command-line options in this process");
        return 1;
    }
    *mode = BackendMode::Opt;
    // SAFETY: argv is a NULL-terminated array of valid C strings that
    // outlives the call, and the backend lock is held.
    unsafe { tsllvm_opt_main((argv.len() - 1) as c_int, argv.as_mut_ptr()) }
}
