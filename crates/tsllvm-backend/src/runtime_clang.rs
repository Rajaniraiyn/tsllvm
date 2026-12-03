// Shared by the Cargo build and the installed compiler's foreign runtime build.
use std::process::Command;

pub const FDLIBM_SOURCE: &str = "numbers/tsllvm_fdlibm.c";
pub const SOURCES: &[&str] = &["tsllvm_rt.c", "strings/tsllvm_normalize.c", FDLIBM_SOURCE];

pub const FLAGS: &[&str] = &[
    "-O2",
    "-fPIC",
    "-ffp-contract=off",
    "-ffunction-sections",
    "-fno-exceptions",
    "-fno-rtti",
    "-Wall",
    "-Wextra",
    "-Wnullable-to-nonnull-conversion",
    "-Wunused-function",
    "-Wthread-safety",
    "-Werror",
];

pub const SIMDUTF_FLAGS: &[&str] = &[
    "-std=c++17",
    "-DSIMDUTF_NO_LIBCXX=1",
    "-fno-strict-aliasing",
    "-Wno-error",
];

pub fn version(clang: &mut Command, llvm_major: &str) -> Result<String, String> {
    let out = clang
        .arg("--version")
        .output()
        .map_err(|e| format!("{clang:?}: {e}"))?;
    let version = String::from_utf8_lossy(&out.stdout);
    let major = version
        .split_once("clang version ")
        .and_then(|(_, rest)| rest.split('.').next());
    if !out.status.success() || major != Some(llvm_major) {
        return Err(format!(
            "{clang:?}: expected Clang {llvm_major} to match LLVM {llvm_major}, got {}{}",
            version.trim(),
            String::from_utf8_lossy(&out.stderr).trim()
        ));
    }
    Ok(version.into_owned())
}
