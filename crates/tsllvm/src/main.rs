#[cfg(feature = "backend")]
mod build_cli;
mod cli;

use cli::{Args, Command, Flag};

use serde::Deserialize;
use std::io::{self, BufRead, BufWriter, Write};
use std::path::Path;
use std::process::ExitCode;
use tsllvm::{ParseMode, check};

fn usage_error(message: &str, help: &str) -> ExitCode {
    eprintln!("error[TSL0001]: {message}\n{help}");
    ExitCode::from(2)
}

fn io_error(message: &str) -> ExitCode {
    eprintln!("error[TSL0002]: {message}");
    ExitCode::from(2)
}

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let Some(name) = args.first() else {
        return usage_error("expected a command", &cli::help());
    };
    if matches!(name.as_str(), "-h" | "--help") {
        return print(&cli::help());
    }
    let Some(command) = Command::parse(name) else {
        return usage_error(&format!("unknown command: {name}"), &cli::help());
    };
    let args = match Args::parse(command, &args[1..]) {
        Ok(args) => args,
        Err(e) => return usage_error(&e, &command.help()),
    };
    if args.has(Flag::Help) {
        return print(&command.help());
    }
    match command {
        Command::Parse => parse_cmd(args),
        Command::Check | Command::EmitMlir => match args.input() {
            Ok(file) => compile_frontend(file, command == Command::EmitMlir),
            Err(e) => usage_error(&e, &command.help()),
        },
        Command::Completions => match args.inputs.as_slice() {
            [shell] => match cli::completions(shell) {
                Ok(script) => print(&script),
                Err(e) => usage_error(&e, &command.help()),
            },
            _ => usage_error("expected one shell name", &command.help()),
        },
        #[cfg(feature = "backend")]
        Command::Build | Command::Run => build_cli::run(args, command),
        #[cfg(not(feature = "backend"))]
        Command::Build | Command::Run => {
            let _ = args.rest;
            usage_error(
                "this tsllvm was built without the code generator (feature `backend`)",
                &command.help(),
            )
        }
    }
}

fn print(text: &str) -> ExitCode {
    match writeln!(io::stdout().lock(), "{}", text.trim_end_matches('\n')) {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => io_error(&format!("stdout: {e}")),
    }
}

fn parse_cmd(args: Args<'_>) -> ExitCode {
    let mode = ParseMode {
        module: args.has(Flag::Module),
        strict: args.has(Flag::Strict),
    };
    if args.has(Flag::Batch) {
        if !args.inputs.is_empty() || mode.module || mode.strict || args.positional {
            return usage_error(
                "--batch reads paths and options from stdin",
                &Command::Parse.help(),
            );
        }
        return run_batch();
    }
    if args.inputs.is_empty() {
        return usage_error("expected at least one input file", &Command::Parse.help());
    }
    run_files(&args.inputs, mode)
}

fn run_files(files: &[&str], mode: ParseMode) -> ExitCode {
    let mut failed = false;
    for file in files {
        let path = Path::new(file);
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

fn compile_frontend(file: &str, emit: bool) -> ExitCode {
    let path = Path::new(file);
    let source = match std::fs::read_to_string(path) {
        Ok(s) => s,
        Err(e) => {
            return io_error(&format!("{file}: {e}"));
        }
    };
    match tsllvm::compile_file_to_mlir(path, &source) {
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
