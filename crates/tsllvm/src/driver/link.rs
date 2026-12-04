//! Link native executables and shared libraries, or publish a static archive.

use std::ffi::{OsStr, OsString};
use std::path::Path;
use std::process::Command;
use tsllvm_backend::{DebugInfo, NativeRequirements, RUNTIME_TARGET};

use super::{BuildError, BuildOptions, BuildStage, intl, library, regexp, run_tool, runtime};

pub(super) fn validate_archive(requirements: &NativeRequirements) -> Result<(), BuildError> {
    if let Some((_, construct)) = intl::required_services(requirements) {
        return Err(BuildStage::Archive.error(format_args!(
            "{construct} requires provider linking, which is unavailable for static libraries"
        )));
    }
    Ok(())
}

pub(super) fn archive(
    opts: &BuildOptions,
    obj: &Path,
    output: &Path,
    scratch: &Path,
    requirements: NativeRequirements,
) -> Result<(), BuildError> {
    let regex = if requirements.regexp_compiler {
        Some(
            regexp::archive(opts, scratch, BuildStage::Archive)?.ok_or_else(|| {
                BuildStage::Archive.error(
                    "runtime RegExp requires libtsllvm_regexp.a for the target; set TSLLVM_REGEXP_ARCHIVE",
                )
            })?,
        )
    } else {
        None
    };
    library::archive(opts, obj, output, regex.as_deref())
}

pub(super) fn executable(
    opts: &BuildOptions,
    obj: &Path,
    output: &Path,
    scratch: &Path,
    runtime_object: Option<&[u8]>,
    requirements: NativeRequirements,
    library_name: Option<&OsStr>,
) -> Result<(), BuildError> {
    let runtime_object = match runtime_object {
        Some(_) if requirements.temporal_runtime => {
            Some(runtime::temporal_object(opts).ok_or_else(|| {
                BuildStage::Link.error("Temporal requires the precompiled Temporal runtime")
            })?)
        }
        object => object,
    };
    let runtime = runtime_object
        .filter(|_| requirements.precompiled_runtime)
        .map(|bytes| {
            let path = scratch.join("runtime.o");
            std::fs::write(&path, bytes).map(|()| path)
        })
        .transpose()
        .map_err(|e| BuildStage::Link.error(e))?;
    let normalization = (runtime.is_some() && requirements.normalization)
        .then(tsllvm_backend::normalization_object)
        .flatten()
        .map(|bytes| {
            let path = scratch.join("normalize.o");
            std::fs::write(&path, bytes).map(|()| path)
        })
        .transpose()
        .map_err(|e| BuildStage::Link.error(e))?;

    let runtime_objects = [runtime.as_deref(), normalization.as_deref()];
    let link = &opts.link;
    let linker = link
        .linker
        .as_ref()
        .map(|path| path.as_os_str().to_owned())
        .or_else(|| std::env::var_os("TSLLVM_CC"));
    if linker.is_none() && opts.target.as_deref().is_some_and(|t| t != RUNTIME_TARGET) {
        return Err(BuildStage::Link
            .error("linking an explicit foreign target requires --linker or TSLLVM_CC"));
    }
    let sanitize = runtime::address_sanitizer();
    let linker = linker.unwrap_or_else(|| {
        if sanitize {
            runtime::clang()
        } else {
            "cc".into()
        }
    });
    let mut cmd = Command::new(&linker);
    if sanitize {
        cmd.arg(runtime::SANITIZERS);
    }
    if let Some(target) = &opts.target {
        let name = Path::new(&linker).file_name().and_then(OsStr::to_str);
        if name.is_some_and(|name| name == "clang" || name.starts_with("clang-")) {
            cmd.arg(format!("--target={target}"));
        }
    }
    let macho = library::is_macho(opts);
    if macho
        && std::env::var_os("MACOSX_DEPLOYMENT_TARGET").is_none()
        && let Some(version) =
            library::macos_deployment_version(opts.target.as_deref().unwrap_or(RUNTIME_TARGET))
    {
        cmd.arg(format!("-mmacosx-version-min={version}"));
    }
    if let Some(root) = &opts.sysroot {
        cmd.arg(if macho { "-isysroot" } else { "--sysroot" })
            .arg(root);
    }
    if let Some(name) = library_name {
        if macho {
            let mut install_name = OsString::from("@rpath/");
            install_name.push(name);
            cmd.args(["-dynamiclib", "-Xlinker", "-install_name", "-Xlinker"])
                .arg(install_name);
        } else {
            cmd.args(["-shared", "-Xlinker", "-soname", "-Xlinker"])
                .arg(name);
        }
    }
    match (link.static_link, link.pie) {
        (true, Some(true)) => {
            cmd.arg("-static-pie");
        }
        (true, _) => {
            cmd.arg("-static");
        }
        (false, Some(true)) => {
            cmd.arg("-pie");
        }
        (false, Some(false)) => {
            cmd.arg("-no-pie");
        }
        (false, None) => {}
    }
    if opts.codegen.sections || runtime_objects.iter().any(Option::is_some) {
        cmd.arg(if macho {
            "-Wl,-dead_strip"
        } else {
            "-Wl,--gc-sections"
        });
    }
    if link.strip {
        cmd.arg(if macho { "-Wl,-S,-x" } else { "-s" });
    } else if !sanitize && matches!(opts.codegen.debug_info, DebugInfo::None) {
        cmd.arg(if macho { "-Wl,-S" } else { "-Wl,--strip-debug" });
    }
    cmd.arg(obj)
        .args(runtime_objects.into_iter().flatten())
        .args(&link.inputs);
    if requirements.regexp_compiler {
        regexp::link(
            &mut cmd,
            opts,
            output.parent().expect("link output directory"),
        )?;
    }
    intl::link(&mut cmd, opts, requirements)?;
    cmd.arg("-lm").arg("-o").arg(output);
    run_tool(BuildStage::Link, "link", &mut cmd, opts.codegen.verbose)
        .map_err(regexp::explain_link_error)
}
