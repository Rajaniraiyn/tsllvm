//! Safe wrappers over tsllvm's C++ backend (MLIR + LLVM, linked in-process).
#![allow(unsafe_code)]

use std::ffi::{CStr, CString, c_char, c_int};
use std::path::Path;

/// The runtime (runtime/tsllvm_rt.c) as LLVM bitcode for the host target.
pub static RUNTIME_BITCODE: &[u8] =
    include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_rt_nanbox.bc"));
static JSC_RUNTIME_BITCODE: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/tsllvm_rt_jsc.bc"));

#[derive(Clone, Copy, Debug, Default)]
pub enum ValueEncoding {
    #[default]
    Nanbox,
    Jsc,
}

unsafe extern "C" {
    fn tsllvm_compile(
        mlir: *const c_char,
        mlir_len: usize,
        runtime: *const c_char,
        runtime_len: usize,
        opt_level: c_int,
        use_jsc_encoding: c_int,
        out_object: *const c_char,
        dump_llvm: *const c_char,
        error: *mut *mut c_char,
    ) -> c_int;
    fn tsllvm_free(p: *mut c_char);
    fn tsllvm_opt_main(argc: c_int, argv: *mut *mut c_char) -> c_int;
}

fn cpath(p: &Path) -> CString {
    CString::new(p.as_os_str().as_encoded_bytes()).expect("path without NUL")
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

/// Lower MLIR and link the runtime matching the selected value encoding.
pub fn compile_to_object_with_encoding(
    mlir: &str,
    opt_level: u8,
    encoding: ValueEncoding,
    out_object: &Path,
    dump_llvm: Option<&Path>,
) -> Result<(), String> {
    let runtime = match encoding {
        ValueEncoding::Nanbox => RUNTIME_BITCODE,
        ValueEncoding::Jsc => JSC_RUNTIME_BITCODE,
    };
    let out = cpath(out_object);
    let dump = dump_llvm.map(cpath);
    let mut error: *mut c_char = std::ptr::null_mut();
    // SAFETY: all pointers are valid for the call; the callee copies what it
    // keeps and returns an owned error string that we free below.
    let rc = unsafe {
        tsllvm_compile(
            mlir.as_ptr().cast(),
            mlir.len(),
            runtime.as_ptr().cast(),
            runtime.len(),
            c_int::from(opt_level),
            c_int::from(matches!(encoding, ValueEncoding::Jsc)),
            out.as_ptr(),
            dump.as_ref().map_or(std::ptr::null(), |d| d.as_ptr()),
            &mut error,
        )
    };
    if rc == 0 {
        return Ok(());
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

/// Run `mlir-opt` with tsllvm's dialects and passes (for FileCheck tests).
pub fn opt_main(args: impl IntoIterator<Item = String>) -> i32 {
    let args: Vec<CString> = args
        .into_iter()
        .map(|a| CString::new(a).expect("argument without NUL"))
        .collect();
    let mut argv: Vec<*mut c_char> = args.iter().map(|a| a.as_ptr().cast_mut()).collect();
    argv.push(std::ptr::null_mut());
    // SAFETY: argv is a NULL-terminated array of valid C strings that
    // outlives the call.
    unsafe { tsllvm_opt_main((argv.len() - 1) as c_int, argv.as_mut_ptr()) }
}
