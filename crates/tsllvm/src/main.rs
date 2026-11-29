use serde::Deserialize;
use std::io::{self, BufRead, BufWriter, Write};
use std::path::{Path, PathBuf};
use std::process::ExitCode;
use tsllvm::{ParseMode, check};

const USAGE: &str = "\
usage: tsllvm build <file> -o <output> [-O0|-O1|-O2|-O3] [--keep-temps <dir>]
                         [-C value-encoding=nanbox|jsc]
       tsllvm run [-C value-encoding=nanbox|jsc] <file> [args...]
       tsllvm emit-mlir <file>    print the dyn-dialect MLIR
       tsllvm parse [--module] [--strict] <file>...
       tsllvm parse --batch       (JSON lines on stdin: {\"path\", \"module\", \"strict\"})

Exit status: 1 on compile errors, 2 on usage or I/O errors. `run` exits with
the program's status.";

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    match args.first().map(String::as_str) {
        Some("parse") => parse_cmd(&args[1..]),
        Some("emit-mlir") => emit_mlir_cmd(&args[1..]),
        #[cfg(feature = "backend")]
        Some("build") => build_cmd(&args[1..]),
        #[cfg(feature = "backend")]
        Some("run") => run_cmd(&args[1..]),
        #[cfg(not(feature = "backend"))]
        Some("build" | "run") => {
            eprintln!("this tsllvm was built without the code generator (feature `backend`)");
            ExitCode::from(2)
        }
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

fn emit_mlir_cmd(args: &[String]) -> ExitCode {
    let [file] = args else {
        eprintln!("{USAGE}");
        return ExitCode::from(2);
    };
    let path = Path::new(file);
    let source = match std::fs::read_to_string(path) {
        Ok(s) => s,
        Err(e) => {
            eprintln!("{file}: {e}");
            return ExitCode::from(2);
        }
    };
    match tsllvm::compile_to_mlir(path, &source) {
        Ok(mlir) => {
            print!("{mlir}");
            ExitCode::SUCCESS
        }
        Err(errs) => {
            for e in errs {
                eprintln!("{e}");
            }
            ExitCode::FAILURE
        }
    }
}

#[cfg(feature = "backend")]
fn parse_codegen_option(arg: Option<&String>) -> Result<tsllvm::driver::ValueEncoding, ExitCode> {
    use tsllvm::driver::ValueEncoding;
    match arg.map(String::as_str) {
        Some("value-encoding=nanbox") => Ok(ValueEncoding::Nanbox),
        Some("value-encoding=jsc") => Ok(ValueEncoding::Jsc),
        Some(s) => {
            eprintln!("invalid codegen option: {s} (expected value-encoding=nanbox or jsc)");
            Err(ExitCode::from(2))
        }
        None => {
            eprintln!("-C requires a codegen option\n{USAGE}");
            Err(ExitCode::from(2))
        }
    }
}

#[cfg(feature = "backend")]
fn build_cmd(args: &[String]) -> ExitCode {
    let mut input = None;
    let mut output = None;
    let mut keep = None;
    let mut opts = tsllvm::driver::BuildOptions::default();
    let mut it = args.iter();
    while let Some(a) = it.next() {
        match a.as_str() {
            "-o" => output = it.next().map(PathBuf::from),
            "--keep-temps" => keep = it.next().map(PathBuf::from),
            "-C" => match parse_codegen_option(it.next()) {
                Ok(encoding) => opts.value_encoding = encoding,
                Err(status) => return status,
            },
            "-O0" | "-O1" | "-O2" | "-O3" => opts.opt_level = a.as_bytes()[2] - b'0',
            s if s.starts_with('-') => {
                eprintln!("unknown flag: {s}\n{USAGE}");
                return ExitCode::from(2);
            }
            s => input = Some(PathBuf::from(s)),
        }
    }
    let (Some(input), Some(output)) = (input, output) else {
        eprintln!("{USAGE}");
        return ExitCode::from(2);
    };
    opts.keep_temps = keep.as_deref();
    match tsllvm::driver::build(&input, &output, &opts) {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("{e}");
            ExitCode::FAILURE
        }
    }
}

#[cfg(feature = "backend")]
fn run_cmd(mut args: &[String]) -> ExitCode {
    let mut opts = tsllvm::driver::BuildOptions::default();
    while args.first().is_some_and(|arg| arg == "-C") {
        match parse_codegen_option(args.get(1)) {
            Ok(encoding) => opts.value_encoding = encoding,
            Err(status) => return status,
        }
        args = &args[2..];
    }
    let Some((file, rest)) = args.split_first() else {
        eprintln!("{USAGE}");
        return ExitCode::from(2);
    };
    let scratch = match tsllvm::driver::Scratch::new(None) {
        Ok(s) => s,
        Err(e) => {
            eprintln!("{e}");
            return ExitCode::from(2);
        }
    };
    let exe = scratch.dir.join("a.out");
    if let Err(e) = tsllvm::driver::build(Path::new(file), &exe, &opts) {
        eprintln!("{e}");
        return ExitCode::FAILURE;
    }
    match std::process::Command::new(&exe).args(rest).status() {
        Ok(status) => ExitCode::from(status.code().unwrap_or(1).clamp(0, 255) as u8),
        Err(e) => {
            eprintln!("{}: {e}", exe.display());
            ExitCode::from(2)
        }
    }
}
