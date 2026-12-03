//! Locate the pattern frontend archive at executable link time.
use super::{BuildError, BuildOptions, BuildStage, Scratch, runtime};
use sha2::{Digest, Sha256};
use std::{
    fs,
    path::{Path, PathBuf},
    process::Command,
};
use tsllvm_backend::RUNTIME_TARGET;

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
        return Err(
            BuildStage::Usage.error("dynamic RegExp requires an x86-64 or AArch64 Linux target")
        );
    }
    Ok(())
}

pub(super) fn archive(
    opts: &BuildOptions,
    scratch: &Path,
    stage: BuildStage,
) -> Result<Option<PathBuf>, BuildError> {
    let Some(target) = linux_abi(opts.target.as_deref().unwrap_or(RUNTIME_TARGET)) else {
        return Ok(None);
    };
    if let Some(path) = std::env::var_os(ARCHIVE_ENV).map(PathBuf::from) {
        return if path.is_file() {
            Ok(Some(path))
        } else {
            Err(stage.error(format_args!(
                "{ARCHIVE_ENV}: {} is not a file",
                path.display()
            )))
        };
    }
    if linux_abi(RUNTIME_TARGET) != Some(target) {
        return Ok(None);
    }
    let exe = std::env::current_exe().map_err(|error| stage.error(error))?;
    if let Some(file) = exe
        .ancestors()
        .skip(1)
        .take(2)
        .map(|dir| dir.join(ARCHIVE))
        .find(|file| file.is_file())
    {
        return Ok(Some(file));
    }
    embedded_archive(scratch, stage)
}

fn embedded_archive(scratch: &Path, stage: BuildStage) -> Result<Option<PathBuf>, BuildError> {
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
    let prepare = || -> std::io::Result<()> {
        fs::create_dir_all(&root)?;
        let publish = Scratch::in_dir(&root, false)?;
        let staged = publish.path().join(ARCHIVE);
        fs::write(&staged, EMBEDDED)?;
        fs::rename(staged, &archive)
    };
    if !archive.is_file() {
        prepare().map_err(|e| {
            stage.error(format_args!(
                "embedded RegExp archive {}: {e}",
                archive.display()
            ))
        })?;
    }
    Ok(Some(archive))
}

pub(super) fn link(
    cmd: &mut Command,
    opts: &BuildOptions,
    scratch: &Path,
) -> Result<(), BuildError> {
    if let Some(archive) = archive(opts, scratch, BuildStage::Link)? {
        // An archive leaves no compiler payload when the runtime reference has
        // been eliminated. The Rust frontend uses the target's ordinary libc.
        cmd.arg(archive).args(["-pthread", "-ldl"]);
    }
    Ok(())
}

pub(super) fn explain_link_error(mut error: BuildError) -> BuildError {
    if error.message.contains("undefined reference")
        && error.message.contains("tsllvm_regexp_compile_linked")
    {
        use std::fmt::Write as _;
        let _ = write!(
            error.message,
            "\nDynamic RegExp needs {ARCHIVE} for the target. Run `mise run build` to stage the host archive or set {ARCHIVE_ENV} to the matching target archive."
        );
    }
    error
}
