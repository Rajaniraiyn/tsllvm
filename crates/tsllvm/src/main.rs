mod build_cli;
mod cli;

use cli::{Command, Tsllvm};

use serde::Deserialize;
use std::ffi::{OsStr, OsString};
use std::io::{self, BufRead, BufWriter, Write};
use std::path::{Path, PathBuf};
use std::process::ExitCode;
use tsllvm_frontend::{ParseMode, check};

fn io_error(message: &str) -> ExitCode {
    eprintln!("error[TSL0002]: {message}");
    ExitCode::from(2)
}

fn main() -> ExitCode {
    let argv: Vec<OsString> = std::env::args_os().skip(1).collect();
    let words = cli::normalize(&argv);
    let words: Vec<&OsStr> = words.iter().map(OsString::as_os_str).collect();
    let command = match Tsllvm::parse_from(&words) {
        Ok(cli) => cli.command,
        Err(usage_rs::Error::Help { cmd, long }) => {
            return print(&cli::help(cmd, long, usage_rs::help::Style::auto()));
        }
        Err(e) => {
            eprint!("{}", cli::failure(&words, &e));
            return ExitCode::from(2);
        }
    };
    if let Some(parked) = command.parked() {
        eprintln!("error: {parked}");
        return ExitCode::from(2);
    }
    match command {
        Command::Build(build) => build_cli::build(&build, &cli::link_order(&words)),
        // Normalizing never changes the number of words, so the forwarded tail is the original.
        Command::Run(run) => {
            let program_args = &argv[argv.len() - run.args.len()..];
            build_cli::run(&run, &cli::link_order(&words), program_args)
        }
        Command::Check(check) => compile_frontend(&check.input, false),
        Command::EmitMlir(emit) => compile_frontend(&emit.input, true),
        Command::Parse(parse) if parse.batch => run_batch(),
        Command::Parse(parse) => run_files(
            &parse.files.unwrap_or_default(),
            ParseMode {
                module: parse.module,
                strict: parse.strict,
            },
        ),
        Command::Completions(completions) => print(&cli::completions(completions.shell)),
    }
}

fn print(text: &str) -> ExitCode {
    match writeln!(io::stdout().lock(), "{}", text.trim_end_matches('\n')) {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => io_error(&format!("stdout: {e}")),
    }
}

fn run_files(files: &[PathBuf], mode: ParseMode) -> ExitCode {
    let mut failed = false;
    for path in files {
        let source = match std::fs::read_to_string(path) {
            Ok(s) => s,
            Err(e) => {
                return io_error(&format!("{}: {e}", path.display()));
            }
        };
        let outcome = check(path, &source, mode);
        for err in &outcome.errors {
            eprintln!("{err}");
        }
        failed |= !outcome.ok;
    }
    if failed {
        ExitCode::FAILURE
    } else {
        ExitCode::SUCCESS
    }
}

#[derive(Deserialize)]
struct BatchItem {
    path: String,
    #[serde(flatten)]
    mode: ParseMode,
}

/// One JSON result line per input line, in order. Unreadable files are reported, not fatal.
fn run_batch() -> ExitCode {
    let stdin = io::stdin();
    let mut out = BufWriter::new(io::stdout().lock());
    for line in stdin.lock().lines() {
        let Ok(line) = line else {
            return ExitCode::from(2);
        };
        if line.trim().is_empty() {
            continue;
        }
        let result = match serde_json::from_str::<BatchItem>(&line) {
            Err(e) => {
                serde_json::json!({ "path": null, "ok": false, "errors": [format!("bad request: {e}")] })
            }
            Ok(item) => match std::fs::read_to_string(&item.path) {
                Err(e) => {
                    serde_json::json!({ "path": item.path, "ok": false, "io_error": e.to_string(), "errors": [] })
                }
                Ok(src) => {
                    let o = check(Path::new(&item.path), &src, item.mode);
                    serde_json::json!({ "path": item.path, "ok": o.ok, "errors": o.errors })
                }
            },
        };
        if writeln!(out, "{result}").is_err() {
            return ExitCode::from(2);
        }
    }
    ExitCode::SUCCESS
}

fn compile_frontend(path: &Path, emit: bool) -> ExitCode {
    let source = match std::fs::read_to_string(path) {
        Ok(s) => s,
        Err(e) => {
            return io_error(&format!("{}: {e}", path.display()));
        }
    };
    match tsllvm_frontend::compile_file_to_mlir(path, &source) {
        Ok(_) if !emit => ExitCode::SUCCESS,
        Ok(mlir) => match io::stdout().lock().write_all(mlir.as_bytes()) {
            Ok(()) => ExitCode::SUCCESS,
            Err(e) => io_error(&format!("stdout: {e}")),
        },
        Err(errs) => {
            for e in errs {
                eprintln!("{e}");
            }
            ExitCode::FAILURE
        }
    }
}
