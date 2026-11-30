//! Link the target-specific, verified ICU service archives only on demand.
use super::{BuildOptions, RUNTIME_TARGET};
use std::{path::PathBuf, process::Command};

pub(super) fn link(cmd: &mut Command, opts: &BuildOptions, required: bool) -> Result<(), String> {
    if !required {
        return Ok(());
    }
    if !cfg!(all(target_os = "linux", target_arch = "x86_64"))
        || opts
            .target
            .as_deref()
            .is_some_and(|target| target != RUNTIME_TARGET)
    {
        return Err("Intl.getCanonicalLocales requires a native Linux x86-64 ICU provider".into());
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
    for input in [
        "lib/libtsllvmicu.a",
        "lib/libicuuc.a",
        "lib/locale/icudt78.o",
    ] {
        let path = provider.join(input);
        if !path.is_file() {
            return Err(format!(
                "Intl.getCanonicalLocales requires {} from the pinned ICU provider",
                path.display(),
            ));
        }
        cmd.arg(path);
    }
    cmd.args(["-lstdc++", "-pthread"]);
    Ok(())
}
