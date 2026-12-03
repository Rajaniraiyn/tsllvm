// Shared by the Cargo build and the installed compiler's foreign runtime build.
use std::process::Command;

pub const VALUE_ENCODING_SOURCES: &[&str] = &["tsllvm_rt.c", "numbers/tsllvm_math.c"];

pub const COMMON_SOURCES: &[&str] = &[
    "heap/tsllvm_heap_native_roots.c",
    "node/tsllvm_node_fs_stat_target.c",
    "node/tsllvm_node_os_memory.c",
    "node/tsllvm_node_os_network_target.c",
    "numbers/tsllvm_decimal.c",
    "numbers/tsllvm_fdlibm.c",
    "numbers/tsllvm_shortest_decimal.c",
    "strings/tsllvm_utf8.c",
];

pub fn bitcode_sources() -> impl Iterator<Item = &'static str> {
    VALUE_ENCODING_SOURCES
        .iter()
        .copied()
        .chain(["strings/tsllvm_normalize.c"])
        .chain(COMMON_SOURCES.iter().copied())
}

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
