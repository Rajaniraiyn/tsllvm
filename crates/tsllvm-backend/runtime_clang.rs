// Shared by the Cargo build and the installed compiler's foreign runtime build.
use std::path::{Path, PathBuf};
use std::process::Command;

pub const FLAGS: &[&str] = &[
    "-O2",
    "-fPIC",
    "-ffp-contract=off",
    "-ffunction-sections",
    "-fno-exceptions",
    "-fno-rtti",
    "-Wall",
    "-Wextra",
    "-Wunused-function",
    "-Werror",
];

pub const DECIMAL_FLAGS: &[&str] = &["-std=c++17", "-fno-strict-aliasing", "-fvisibility=hidden"];

pub fn llvm_link(clang: &Path, major: &str) -> PathBuf {
    let versioned = format!("llvm-link-{major}");
    if let Some(parent) = clang.parent().filter(|p| !p.as_os_str().is_empty()) {
        for name in [versioned.as_str(), "llvm-link"] {
            let path = parent.join(name);
            if path.is_file() {
                return path;
            }
        }
    }
    if let Some(path) = std::env::var_os("PATH") {
        for dir in std::env::split_paths(&path) {
            let path = dir.join(&versioned);
            if path.is_file() {
                return path;
            }
        }
    }
    PathBuf::from("llvm-link")
}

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
