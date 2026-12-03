use super::{BuildError, BuildOptions, BuildStage, run_tool};
use std::{fs, path::Path, process::Command};
use tsllvm_backend::RUNTIME_TARGET;

pub(super) fn archive(
    opts: &BuildOptions,
    obj: &Path,
    output: &Path,
    regexp: Option<&Path>,
) -> Result<(), BuildError> {
    let archiver = opts
        .link
        .archiver
        .as_ref()
        .map(|path| path.as_os_str().to_owned())
        .or_else(|| std::env::var_os("TSLLVM_AR"))
        .unwrap_or_else(|| "ar".into());
    let archiver = if Path::new(&archiver).components().count() > 1 {
        std::path::absolute(archiver)
            .map_err(|e| BuildStage::Archive.error(e))?
            .into_os_string()
    } else {
        archiver
    };
    let mut cmd = Command::new(archiver);
    if let Some(regexp) = regexp {
        // Merge the archive members instead of nesting an archive that the
        // consumer's linker cannot index.
        let dir = obj.parent().expect("object output directory");
        let staged = dir.join("regexp-input.a");
        fs::hard_link(regexp, &staged)
            .or_else(|_| fs::copy(regexp, &staged).map(|_| ()))
            .map_err(|e| BuildStage::Archive.path_error(regexp, e))?;
        let manifest = dir.join("archive.mri");
        fs::write(
            &manifest,
            "CREATE program.a\nADDMOD program.o\nADDLIB regexp-input.a\nSAVE\nEND\n",
        )
        .map_err(|e| BuildStage::Archive.path_error(&manifest, e))?;
        cmd.current_dir(dir)
            .arg("-M")
            .stdin(fs::File::open(manifest).map_err(|e| BuildStage::Archive.error(e))?);
    } else {
        cmd.arg("rcs").arg(output).arg(obj);
    }
    run_tool(
        BuildStage::Archive,
        "archive",
        &mut cmd,
        opts.codegen.verbose,
    )
}

pub(super) fn validate(opts: &BuildOptions) -> Result<(), BuildError> {
    if opts.script || opts.test262_host || opts.link.static_link || opts.link.pie.is_some() {
        return Err(BuildStage::Usage.error(
            "library kinds require an ES module and do not support executable link mode flags",
        ));
    }
    if opts.kind == super::Kind::Staticlib
        && (opts.link.linker.is_some()
            || !opts.link.inputs.is_empty()
            || !opts.link.ffi_paths.is_empty()
            || opts.link.strip)
    {
        return Err(BuildStage::Usage.error(
            "static archives do not run a native linker; pass link options when linking the archive",
        ));
    }
    if opts.kind == super::Kind::Dylib && opts.codegen.relocation_model.as_deref() == Some("static")
    {
        return Err(BuildStage::Usage.error("shared libraries require position-independent code"));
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

pub(super) fn macos_deployment_version(target: &str) -> Option<&str> {
    target
        .split('-')
        .find_map(|part| {
            part.strip_prefix("macosx")
                .or_else(|| part.strip_prefix("macos"))
        })
        .filter(|version| !version.is_empty())
}

#[cfg(test)]
mod tests {
    use super::macos_deployment_version;

    #[test]
    fn reads_the_deployment_floor_from_macos_targets() {
        assert_eq!(
            macos_deployment_version("arm64-apple-macosx14.0.0"),
            Some("14.0.0")
        );
        assert_eq!(
            macos_deployment_version("aarch64-apple-macos15.2"),
            Some("15.2")
        );
        assert_eq!(macos_deployment_version("arm64-apple-macosx"), None);
        assert_eq!(macos_deployment_version("aarch64-apple-darwin"), None);
        assert_eq!(macos_deployment_version("aarch64-linux-gnu"), None);
    }
}
