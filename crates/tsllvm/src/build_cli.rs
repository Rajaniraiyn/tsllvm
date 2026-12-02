use crate::cli::{Build, Run};
use std::ffi::OsString;
use std::path::Path;
use std::process::ExitCode;
use tsllvm::driver::{BuildError, BuildOptions, BuildTimings, build_timed};

pub fn build(build: &Build, order: &[&str]) -> ExitCode {
    let opts = build.options(order);
    report(build_reported(
        &build.input,
        build.output.as_deref(),
        &opts,
        build.native.time_phases,
    ))
}

/// Build `run.input` to a temporary executable and run it with `program_args`.
pub fn run(run: &Run, order: &[&str], program_args: &[OsString]) -> ExitCode {
    let scratch = match tsllvm::driver::Scratch::new() {
        Ok(scratch) => scratch,
        Err(e) => return super::io_error(&e),
    };
    let exe = scratch.path().join(if cfg!(windows) {
        "program.exe"
    } else {
        "program"
    });
    let opts = run.native.options(order);
    if let Err(e) = build_reported(&run.input, Some(&exe), &opts, run.native.time_phases) {
        return report(Err(e));
    }
    match std::process::Command::new(&exe).args(program_args).status() {
        Ok(status) => {
            #[cfg(unix)]
            {
                use std::os::unix::process::ExitStatusExt;
                if let Some(signal) = status.signal() {
                    return ExitCode::from((128 + signal) as u8);
                }
            }
            ExitCode::from(status.code().unwrap_or(1) as u8)
        }
        Err(e) => super::io_error(&format!("{}: {e}", exe.display())),
    }
}

fn report(result: Result<(), BuildError>) -> ExitCode {
    match result {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("{}", e.message);
            ExitCode::from(e.status)
        }
    }
}

fn build_reported(
    input: &Path,
    output: Option<&Path>,
    opts: &BuildOptions,
    time_phases: bool,
) -> Result<(), BuildError> {
    let mut timings = BuildTimings::default();
    let result = build_timed(input, output, opts, time_phases.then_some(&mut timings));
    if time_phases {
        let b = timings.backend;
        let record = serde_json::json!({
            "frontend": timings.frontend,
            "mlir_parse": b.mlir_parse,
            "mlir_passes": b.mlir_passes,
            "runtime_prepare": timings.runtime_prepare,
            "runtime_load": b.runtime_load,
            "llvm_translate": b.llvm_translate,
            "runtime_link": b.runtime_link,
            "llvm_opt": b.llvm_opt,
            "codegen": b.codegen,
            "system_link": timings.system_link,
        });
        eprintln!("tsllvm-time-ns: {record}");
    }
    result
}
