//! Safe wrappers over tsllvm's C++ backend (MLIR + LLVM, linked in-process).
#![allow(unsafe_code)]

use std::ffi::{CStr, CString, c_char, c_int};
use std::path::Path;
use std::ptr::null;
use std::sync::Mutex;

// Supplies the static libzstd that LLVM's archives reference.
#[cfg(feature = "static-llvm")]
use zstd_sys as _;

/// The runtime (runtime/tsllvm_rt.c) as LLVM bitcode for the host target.
pub static RUNTIME_BITCODE: &[u8] =
    include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_rt_nanbox.bc"));
static JSC_RUNTIME_BITCODE: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_rt_jsc.bc"));
#[path = "../runtime_clang.rs"]
pub mod runtime_clang;

pub static SIMDUTF_BITCODE: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_simdutf.bc"));
pub static FAST_FLOAT_BITCODE: &[u8] =
    include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_decimal.bc"));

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
    pub time_passes: bool,
    pub sections: bool,
    pub keep_builtins: bool,
    pub disable_stable_own_data: bool,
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

/// Elapsed nanoseconds for the backend phases reached by one compilation.
#[derive(Default)]
#[repr(C)]
pub struct PhaseTimings {
    pub mlir_parse: u64,
    pub mlir_passes: u64,
    pub runtime_load: u64,
    pub llvm_translate: u64,
    pub runtime_link: u64,
    pub llvm_opt: u64,
    pub codegen: u64,
}

// Match TsllvmCompileOptionsV1 in cpp/BackendOptions.h.
#[repr(C)]
struct CompileOptionsV1 {
    version: u32,
    flags: u32,
    opt_level: u32,
    pipeline: *const c_char,
    target: *const c_char,
    cpu: *const c_char,
    features: *const c_char,
    relocation_model: *const c_char,
    code_model: *const c_char,
    arguments: *const *const c_char,
    argument_count: usize,
    lowered_mlir: *const c_char,
    llvm_ir: *const c_char,
    bitcode: *const c_char,
    assembly: *const c_char,
    object: *const c_char,
}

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
        options: *const CompileOptionsV1,
        timings: *mut PhaseTimings,
        requirements: *mut u32,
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

#[derive(Default)]
pub struct NativeRequirements {
    pub precompiled_runtime: bool,
    pub normalization: bool,
    pub intl_locale: bool,
    pub intl_number: bool,
    pub intl_number_locale: bool,
    pub intl_collator: bool,
    pub intl_collator_locale: bool,
    pub intl_date: bool,
    pub intl_date_locale: bool,
    pub intl_plural: bool,
    pub intl_plural_locale: bool,
    pub intl_relative: bool,
    pub intl_relative_locale: bool,
    pub regexp_compiler: bool,
    pub intl_segmenter: bool,
    pub intl_segmenter_locale: bool,
    pub intl_list: bool,
    pub intl_list_locale: bool,
    pub intl_locale_week: bool,
    pub intl_locale_values: bool,
    pub intl_display: bool,
    pub intl_display_locale: bool,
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
        flags: u32::from(opts.verbose)
            | (u32::from(opts.print_passes) << 1)
            | (u32::from(opts.time_passes) << 2)
            | (u32::from(opts.sections) << 3)
            | (u32::from(matches!(opts.value_encoding, ValueEncoding::Jsc)) << 4)
            | (u32::from(opts.flush_native_stdio) << 5)
            | (u32::from(opts.keep_builtins) << 6)
            | (u32::from(opts.separate_runtime) << 7)
            | (u32::from(opts.disable_stable_own_data) << 8)
            | (u32::from(opts.library) << 9)
            | (u32::from(opts.hot_cold_splitting) << 12)
            | match opts.debug_info {
                DebugInfo::None => 0,
                DebugInfo::LineTables => 1 << 10,
                DebugInfo::Full => 1 << 11,
            },
        opt_level: opts.optimization as u32,
        pipeline: ptr(&pipeline),
        target: ptr(&target),
        cpu: ptr(&cpu),
        features: ptr(&features),
        relocation_model: ptr(&relocation_model),
        code_model: ptr(&code_model),
        arguments: argv.as_ptr(),
        argument_count: argv.len(),
        lowered_mlir: ptr(&lowered_mlir),
        llvm_ir: ptr(&llvm_ir),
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
            &options,
            timings.map_or(std::ptr::null_mut(), std::ptr::from_mut),
            &mut requirements,
            &mut error,
        )
    };
    if rc == 0 {
        return Ok(NativeRequirements {
            precompiled_runtime: requirements & (1 << 30) != 0,
            regexp_compiler: requirements & (1 << 31) != 0,
            normalization: requirements & 1 != 0,
            intl_locale: requirements & 2 != 0,
            intl_number: requirements & 4 != 0,
            intl_number_locale: requirements & 128 != 0,
            intl_collator: requirements & 8 != 0,
            intl_collator_locale: requirements & 2048 != 0,
            intl_date: requirements & 16 != 0,
            intl_date_locale: requirements & 4096 != 0,
            intl_plural: requirements & 32 != 0,
            intl_plural_locale: requirements & 65536 != 0,
            intl_relative: requirements & 64 != 0,
            intl_relative_locale: requirements & 32768 != 0,
            intl_segmenter: requirements & 256 != 0,
            intl_segmenter_locale: requirements & 131072 != 0,
            intl_list: requirements & 512 != 0,
            intl_list_locale: requirements & 8192 != 0,
            intl_locale_week: requirements & 16384 != 0,
            intl_locale_values: requirements & 524288 != 0,
            intl_display: requirements & 1024 != 0,
            intl_display_locale: requirements & 262144 != 0,
        });
    }
    if error.is_null() {
        return Err("code generation failed".into());
    }
    // SAFETY: error is a NUL-terminated string allocated by the backend.
    let msg = unsafe { CStr::from_ptr(error) }
        .to_string_lossy()
        .into_owned();
    unsafe { tsllvm_free(error) };
    Err(msg)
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
