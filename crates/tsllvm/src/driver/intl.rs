//! Link the target-specific ICU service archives only on demand.
use super::{BuildOptions, NativeRequirements, RUNTIME_TARGET};
use std::{path::PathBuf, process::Command};

pub(super) fn link(
    cmd: &mut Command,
    opts: &BuildOptions,
    requirements: NativeRequirements,
) -> Result<(), String> {
    if !requirements.intl_locale && !requirements.intl_number {
        return Ok(());
    }
    let construct = if requirements.intl_number {
        "Intl.NumberFormat"
    } else {
        "Intl.getCanonicalLocales"
    };
    if !cfg!(all(target_os = "linux", target_arch = "x86_64"))
        || opts
            .target
            .as_deref()
            .is_some_and(|target| target != RUNTIME_TARGET)
    {
        return Err(format!(
            "{construct} requires a native Linux x86-64 ICU provider"
        ));
    }
    let provider = match std::env::var_os("TSLLVM_INTL_PROVIDER") {
        Some(path) => PathBuf::from(path),
        None => {
            let compiler = std::env::current_exe().map_err(|error| error.to_string())?;
            compiler
                .parent()
                .ok_or("cannot locate the directory containing the tsllvm compiler")?
                .join("intl-provider")
        }
    };
    let mut inputs = vec![provider.join("lib/libtsllvmicu.a")];
    if requirements.intl_number {
        let profile = opts.intl_locales.as_deref().unwrap_or("en-US");
        if profile != "all"
            && !profile
                .split(',')
                .any(|tag| tag.eq_ignore_ascii_case("en-US"))
        {
            return Err(
                "the native en-US Intl.NumberFormat path requires en-US in -C intl-locales".into(),
            );
        }
        inputs.push(provider.join("lib/libicui18n.a"));
        inputs.push(provider.join("lib/libicuuc.a"));
        inputs.push(provider.join("lib/number").join(profile).join("icudt78.o"));
    } else {
        inputs.push(provider.join("lib/libicuuc.a"));
        inputs.push(provider.join("lib/locale/icudt78.o"));
    }
    for input in inputs {
        if !input.is_file() {
            return Err(format!(
                "{construct} requires {} from the pinned ICU provider",
                input.display(),
            ));
        }
        cmd.arg(input);
    }
    cmd.args(["-lstdc++", "-pthread"]);
    Ok(())
}
