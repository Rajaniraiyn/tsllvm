//! Locate the pattern frontend archive at executable link time.
use super::{BuildError, BuildOptions, RUNTIME_TARGET};
use std::{path::PathBuf, process::Command};

const ARCHIVE: &str = "libtsllvm_regexp.a";
const ARCHIVE_ENV: &str = "TSLLVM_REGEXP_ARCHIVE";

fn linux_abi(target: &str) -> Option<(&str, &str)> {
    let (arch, system) = target.split_once('-')?;
    let abi = system
        .strip_prefix("linux-")
        .or_else(|| system.split_once("-linux-").map(|(_, abi)| abi))?;
    matches!(arch, "x86_64" | "aarch64").then_some((arch, abi))
}

pub(super) fn validate(mlir: &str, opts: &BuildOptions) -> Result<(), BuildError> {
    if linux_abi(opts.target.as_deref().unwrap_or(RUNTIME_TARGET)).is_none()
        && mlir.lines().any(|line| line.trim() == "dyn.regexp.require")
    {
        return Err(BuildError::usage(
            "dynamic RegExp requires an x86-64 or AArch64 Linux target",
        ));
    }
    Ok(())
}

pub(super) fn link(cmd: &mut Command, opts: &BuildOptions) -> Result<(), String> {
    let Some(target) = linux_abi(opts.target.as_deref().unwrap_or(RUNTIME_TARGET)) else {
        return Ok(());
    };
    let explicit = std::env::var_os(ARCHIVE_ENV).map(PathBuf::from);
    let archive = if let Some(path) = explicit {
        if !path.is_file() {
            return Err(format!("{ARCHIVE_ENV}: {} is not a file", path.display()));
        }
        Some(path)
    } else if linux_abi(RUNTIME_TARGET) == Some(target) {
        let exe = std::env::current_exe().map_err(|error| error.to_string())?;
        exe.ancestors()
            .skip(1)
            .take(2)
            .map(|dir| dir.join(ARCHIVE))
            .find(|file| file.is_file())
    } else {
        None
    };
    if let Some(archive) = archive {
        // An archive leaves no compiler payload when the runtime reference has
        // been eliminated. The Rust frontend uses the target's ordinary libc.
        cmd.arg(archive).args(["-pthread", "-ldl"]);
    }
    Ok(())
}

pub(super) fn explain_link_error(error: String) -> String {
    if error.contains("undefined reference") && error.contains("tsllvm_regexp_compile_native") {
        format!(
            "{error}\nDynamic RegExp needs {ARCHIVE} for the target. Run `mise run build` to stage the host archive or set {ARCHIVE_ENV} to the matching target archive."
        )
    } else {
        error
    }
}
