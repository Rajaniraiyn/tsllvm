//! Locate the pattern frontend archive at executable link time.
use super::{BuildError, BuildOptions, RUNTIME_TARGET, Scratch, runtime};
use sha2::{Digest, Sha256};
use std::{
    fs,
    path::{Path, PathBuf},
    process::Command,
};

const ARCHIVE: &str = "libtsllvm_regexp.a";
const ARCHIVE_ENV: &str = "TSLLVM_REGEXP_ARCHIVE";
const EMBEDDED: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/release-regexp.a"));

fn linux_abi(target: &str) -> Option<(&str, &str)> {
    let (arch, system) = target.split_once('-')?;
    let abi = system
        .strip_prefix("linux-")
        .or_else(|| system.split_once("-linux-").map(|(_, abi)| abi))?;
    matches!(arch, "x86_64" | "aarch64").then_some((arch, abi))
}

pub(super) fn validate(mlir: &str, opts: &BuildOptions) -> Result<(), BuildError> {
    if linux_abi(opts.target.as_deref().unwrap_or(RUNTIME_TARGET)).is_none()
        && mlir
            .lines()
            .any(|line| line.split_ascii_whitespace().next() == Some("dyn.regexp.require"))
    {
        return Err(BuildError::usage(
            "dynamic RegExp requires an x86-64 or AArch64 Linux target",
        ));
    }
    Ok(())
}

pub(super) fn archive(opts: &BuildOptions, scratch: &Path) -> Result<Option<PathBuf>, String> {
    let Some(target) = linux_abi(opts.target.as_deref().unwrap_or(RUNTIME_TARGET)) else {
        return Ok(None);
    };
    if let Some(path) = std::env::var_os(ARCHIVE_ENV).map(PathBuf::from) {
        return if path.is_file() {
            Ok(Some(path))
        } else {
            Err(format!("{ARCHIVE_ENV}: {} is not a file", path.display()))
        };
    }
    if linux_abi(RUNTIME_TARGET) != Some(target) {
        return Ok(None);
    }
    let exe = std::env::current_exe().map_err(|error| error.to_string())?;
    if let Some(file) = exe
        .ancestors()
        .skip(1)
        .take(2)
        .map(|dir| dir.join(ARCHIVE))
        .find(|file| file.is_file())
    {
        return Ok(Some(file));
    }
    embedded_archive(scratch)
}

fn embedded_archive(scratch: &Path) -> Result<Option<PathBuf>, String> {
    if EMBEDDED.is_empty() {
        return Ok(None);
    }
    // Multiple links share a complete archive. Publishing by rename keeps a
    // concurrent linker from observing a partial file.
    let root = runtime::cache_dir().map_or_else(|| scratch.to_path_buf(), |dir| dir.join("regexp"));
    let key: String = Sha256::digest(EMBEDDED)
        .iter()
        .map(|byte| format!("{byte:02x}"))
        .collect();
    let archive = root.join(format!("{key}.a"));
    let prepare = || -> Result<(), String> {
        fs::create_dir_all(&root).map_err(|e| e.to_string())?;
        let publish = Scratch::in_dir(&root, false)?;
        let staged = publish.path().join(ARCHIVE);
        fs::write(&staged, EMBEDDED).map_err(|e| e.to_string())?;
        fs::rename(staged, &archive).map_err(|e| e.to_string())
    };
    if !archive.is_file() {
        prepare().map_err(|e| format!("embedded RegExp archive {}: {e}", archive.display()))?;
    }
    Ok(Some(archive))
}

pub(super) fn link(cmd: &mut Command, opts: &BuildOptions, scratch: &Path) -> Result<(), String> {
    if let Some(archive) = archive(opts, scratch)? {
        // An archive leaves no compiler payload when the runtime reference has
        // been eliminated. The Rust frontend uses the target's ordinary libc.
        cmd.arg(archive).args(["-pthread", "-ldl"]);
    }
    Ok(())
}

pub(super) fn explain_link_error(error: String) -> String {
    if error.contains("undefined reference") && error.contains("tsllvm_regexp_compile_linked") {
        format!(
            "{error}\nDynamic RegExp needs {ARCHIVE} for the target. Run `mise run build` to stage the host archive or set {ARCHIVE_ENV} to the matching target archive."
        )
    } else {
        error
    }
}
