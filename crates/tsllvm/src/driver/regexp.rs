//! The native RegExp compiler is an optional host shared library.
use super::{BuildError, BuildOptions, RUNTIME_TARGET};
use std::{path::PathBuf, process::Command};

const LIBRARY: &str = "libtsllvm.so";

pub(super) fn needed(mlir: &str, opts: &BuildOptions) -> Result<bool, BuildError> {
    let needed = mlir
        .lines()
        .any(|line| line.contains(" = dyn.regexp.dynamic "));
    if needed
        && (!cfg!(target_os = "linux")
            || opts
                .target
                .as_deref()
                .is_some_and(|target| target != RUNTIME_TARGET)
            || opts.link.static_link)
    {
        return Err(BuildError::usage(
            "dynamic RegExp requires a native Linux executable with shared-library linking",
        ));
    }
    Ok(needed)
}

pub(super) fn link(cmd: &mut Command) -> Result<(), String> {
    let exe = std::env::current_exe().map_err(|error| error.to_string())?;
    let mut parents = exe.ancestors().skip(1).take(2);
    let directory = parents
        .find(|dir| dir.join(LIBRARY).is_file())
        .ok_or_else(|| format!("dynamic RegExp requires {LIBRARY} beside the tsllvm compiler"))?;
    // Use a library name, so a deployed copy can resolve it beside the app or
    // through the normal system loader search.
    for path in [PathBuf::from("$ORIGIN"), directory.to_owned()] {
        cmd.args(["-Xlinker", "-rpath", "-Xlinker"]).arg(path);
    }
    cmd.args(["-L"]).arg(directory);
    cmd.args([
        "-Wl,--push-state,--as-needed",
        "-l:libtsllvm.so",
        "-Wl,--pop-state",
    ]);
    Ok(())
}
