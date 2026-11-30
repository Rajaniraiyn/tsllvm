//! Link the target-specific ICU service archives only on demand.
use super::{BuildOptions, NativeRequirements, RUNTIME_TARGET};
use std::{path::PathBuf, process::Command};

pub(super) fn link(
    cmd: &mut Command,
    opts: &BuildOptions,
    requirements: NativeRequirements,
) -> Result<(), String> {
    let (construct, service) = match (requirements.intl_number, requirements.intl_collator) {
        (true, true) => ("Intl.NumberFormat and Intl.Collator", "number,collator"),
        (true, false) => ("Intl.NumberFormat", "number"),
        (false, true) => ("Intl.Collator", "collator"),
        (false, false) if requirements.intl_locale => ("Intl.getCanonicalLocales", "locale"),
        (false, false) => return Ok(()),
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
    if service != "locale" {
        let profile = opts.intl_locales.as_deref().unwrap_or("en-US");
        if profile != "all"
            && !profile
                .split(',')
                .any(|tag| tag.eq_ignore_ascii_case("en-US"))
        {
            return Err(format!(
                "the native en-US {construct} path requires en-US in -C intl-locales"
            ));
        }
        inputs.push(provider.join("lib/libicui18n.a"));
        inputs.push(provider.join("lib/libicuuc.a"));
        inputs.push(
            provider
                .join("lib")
                .join(service)
                .join(profile)
                .join("icudt78.o"),
        );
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
