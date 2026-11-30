#[cfg(feature = "backend")]
mod build_cli;

use serde::Deserialize;
use std::io::{self, BufRead, BufWriter, Write};
use std::path::{Path, PathBuf};
use std::process::ExitCode;
use tsllvm::{ParseMode, check};

const USAGE: &str = "\
usage: tsllvm build <file> [options]   see tsllvm build --help
       tsllvm run [build options] <file> [args...]    see tsllvm run --help
       tsllvm emit-mlir [--] <file>    print the dyn-dialect MLIR
       tsllvm parse [--module] [--strict] [--] <file>...
       tsllvm parse --batch       (JSON lines on stdin: {\"path\", \"module\", \"strict\"})

Exit status: 1 on compile errors, 2 on usage or I/O errors. `run` exits with
the program's status (128 + signal on Unix if terminated by a signal).";

const PARSE_HELP: &str =
    "usage: tsllvm parse [--module] [--strict] [--] <file>...\n       tsllvm parse --batch";
const EMIT_HELP: &str = "usage: tsllvm emit-mlir [--] <file>";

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
    match args.first().map(String::as_str) {
        Some("parse") => parse_cmd(&args[1..]),
        Some("emit-mlir") => emit_mlir_cmd(&args[1..]),
        #[cfg(feature = "backend")]
        Some("build") => build_cli::run(&args[1..]),
        #[cfg(feature = "backend")]
        Some("run") => build_cli::run_program(&args[1..]),
        #[cfg(not(feature = "backend"))]
        Some("build" | "run") => usage_error(
            "this tsllvm was built without the code generator (feature `backend`)",
            USAGE,
        ),
        Some("-h" | "--help") => {
            println!("{USAGE}");
            ExitCode::SUCCESS
        }
        Some(command) => usage_error(&format!("unknown command: {command}"), USAGE),
        None => usage_error("expected a command", USAGE),
    }
}

fn parse_cmd(args: &[String]) -> ExitCode {
    if matches!(args, [arg] if arg == "-h" || arg == "--help") {
        println!("{PARSE_HELP}");
        return ExitCode::SUCCESS;
    }
    let mut mode = ParseMode::default();
    let mut batch = false;
    let mut files = Vec::new();
    let mut positional = false;
    for a in args {
        if positional {
            files.push(PathBuf::from(a));
            continue;
        }

        match a.as_str() {
            "--module" => mode.module = true,
            "--strict" => mode.strict = true,
            "--batch" => batch = true,
            "--" => positional = true,
            s if s.starts_with('-') => {
                return usage_error(&format!("unknown flag: {s}"), PARSE_HELP);
            }
            s => files.push(PathBuf::from(s)),
        }
    }
    if batch {
        if !files.is_empty() || mode.module || mode.strict || positional {
            return usage_error("--batch reads paths and options from stdin", PARSE_HELP);
        }
        run_batch()
    } else {
        run_files(&files, mode)
    }
}

fn run_files(files: &[PathBuf], mode: ParseMode) -> ExitCode {
    if files.is_empty() {
        return usage_error("expected at least one input file", PARSE_HELP);
    }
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

fn emit_mlir_cmd(args: &[String]) -> ExitCode {
    let file = match args {
        [arg] if arg == "-h" || arg == "--help" => {
            println!("{EMIT_HELP}");
            return ExitCode::SUCCESS;
        }
        [flag, file] if flag == "--" => file,
        [file] if !file.starts_with('-') => file,
        _ => return usage_error("expected one input file", EMIT_HELP),
    };
    let path = Path::new(file);
    let source = match std::fs::read_to_string(path) {
        Ok(s) => s,
        Err(e) => {
            return io_error(&format!("{file}: {e}"));
        }
    };
    match tsllvm::compile_file_to_mlir(path, &source) {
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
