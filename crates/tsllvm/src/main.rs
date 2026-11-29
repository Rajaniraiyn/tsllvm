use serde::Deserialize;
use std::io::{self, BufRead, BufWriter, Write};
use std::path::{Path, PathBuf};
use std::process::ExitCode;
use tsllvm::{ParseMode, check};

const USAGE: &str = "\
usage: tsllvm parse [--module] [--strict] <file>...
       tsllvm parse --batch    (JSON lines on stdin: {\"path\", \"module\", \"strict\"})

Parses each file and reports syntax and early errors.
Exit status is 1 if any file fails, 2 on usage or I/O errors.";

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    match args.first().map(String::as_str) {
        Some("parse") => parse_cmd(&args[1..]),
        Some("-h" | "--help") => {
            println!("{USAGE}");
            ExitCode::SUCCESS
        }
        _ => {
            eprintln!("{USAGE}");
            ExitCode::from(2)
        }
    }
}

fn parse_cmd(args: &[String]) -> ExitCode {
    let mut mode = ParseMode::default();
    let mut batch = false;
    let mut files = Vec::new();
    for a in args {
        match a.as_str() {
            "--module" => mode.module = true,
            "--strict" => mode.strict = true,
            "--batch" => batch = true,
            s if s.starts_with('-') => {
                eprintln!("unknown flag: {s}\n{USAGE}");
                return ExitCode::from(2);
            }
            s => files.push(PathBuf::from(s)),
        }
    }
    if batch {
        run_batch()
    } else {
        run_files(&files, mode)
    }
}

fn run_files(files: &[PathBuf], mode: ParseMode) -> ExitCode {
    if files.is_empty() {
        eprintln!("{USAGE}");
        return ExitCode::from(2);
    }
    let mut failed = false;
    for path in files {
        let source = match std::fs::read_to_string(path) {
            Ok(s) => s,
            Err(e) => {
                eprintln!("{}: {e}", path.display());
                return ExitCode::from(2);
            }
        };
        let outcome = check(path, &source, mode);
        for err in &outcome.errors {
            eprintln!("{}: {err}", path.display());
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
