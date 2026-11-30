//! Materialize a native matcher emitted by the shared RegExp compiler.

use std::ffi::{CStr, c_char};

unsafe extern "C" {
    fn tsllvm_jit_regexp_matcher(
        mlir: *const u8,
        length: usize,
        name: *const u8,
        name_length: usize,
        helpers: *const usize,
        helper_count: usize,
        error: *mut *mut c_char,
    ) -> usize;
}

/// # Safety
///
/// Every helper address must be a live function with the signature and order
/// specified by the RegExp matcher ABI. These functions must outlive the JIT.
pub unsafe fn materialize(mlir: &str, name: &str, helpers: &[usize]) -> Result<usize, String> {
    let mut error = std::ptr::null_mut();
    let address = unsafe {
        tsllvm_jit_regexp_matcher(
            mlir.as_ptr(),
            mlir.len(),
            name.as_ptr(),
            name.len(),
            helpers.as_ptr(),
            helpers.len(),
            &mut error,
        )
    };
    if address != 0 {
        return Ok(address);
    }
    if error.is_null() {
        return Err("RegExp JIT failed".into());
    }
    let message = unsafe { CStr::from_ptr(error) }
        .to_string_lossy()
        .into_owned();
    unsafe { super::tsllvm_free(error) };
    Err(message)
}
