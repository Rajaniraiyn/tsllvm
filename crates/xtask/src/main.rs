//! `cargo xtask <task>`: conformance and differential testing.

mod difftest;
mod proc;
mod test262;

use std::path::PathBuf;
use std::process::ExitCode;

const USAGE: &str = "\
usage: cargo xtask test262 [--shard I/N] [--update-baseline] [PREFIX...]
       cargo xtask difftest [--opt N] [--tsllvm PATH] [--node PATH] [FILE...]";

pub fn root() -> PathBuf {
    PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("../..")
        .canonicalize()
        .unwrap()
}

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let result = match args.first().map(String::as_str) {
        Some("test262") => test262::main(&args[1..]),
        Some("difftest") => difftest::main(&args[1..]),
        _ => Err(USAGE.to_string()),
    };
    match result {
        Ok(true) => ExitCode::SUCCESS,
        Ok(false) => ExitCode::FAILURE,
        Err(e) => {
            eprintln!("{e}");
            ExitCode::from(2)
        }
    }
}
