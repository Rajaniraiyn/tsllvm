use super::{BuildError, BuildOptions, RUNTIME_TARGET, run_tool};
use std::{path::Path, process::Command};

pub(super) fn archive(opts: &BuildOptions, obj: &Path, output: &Path) -> Result<(), String> {
    let archiver = opts
        .link
        .archiver
        .as_ref()
        .map(|path| path.as_os_str().to_owned())
        .or_else(|| std::env::var_os("TSLLVM_AR"))
        .unwrap_or_else(|| "ar".into());
    let mut cmd = Command::new(archiver);
    cmd.arg("rcs").arg(output).arg(obj);
    run_tool("archive", &mut cmd, opts.codegen.verbose)
}

pub(super) fn validate(opts: &BuildOptions) -> Result<(), BuildError> {
    if opts.script || opts.test262_host || opts.link.static_link || opts.link.pie.is_some() {
        return Err(BuildError::usage(
            "library kinds require an ES module and do not support executable link mode flags",
        ));
    }
    if opts.kind == super::Kind::Staticlib
        && (opts.link.linker.is_some()
            || !opts.link.inputs.is_empty()
            || !opts.link.ffi_paths.is_empty()
            || opts.link.strip)
    {
        return Err(BuildError::usage(
            "static archives do not run a native linker; pass link options when linking the archive",
        ));
    }
    if opts.kind == super::Kind::Dylib && opts.codegen.relocation_model.as_deref() == Some("static")
    {
        return Err(BuildError::usage(
            "shared libraries require position-independent code",
        ));
    }
    Ok(())
}

pub(super) fn is_macho(opts: &BuildOptions) -> bool {
    opts.target
        .as_deref()
        .unwrap_or(RUNTIME_TARGET)
        .split('-')
        .any(|part| part.starts_with("darwin") || part.starts_with("macos"))
}
