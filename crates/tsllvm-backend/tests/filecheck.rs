//! A minimal lit: run every `// RUN:` line in tests/mlir/**/*.mlir through
//! bash with pipefail, substituting `%s` and `tsllvm-opt`. FileCheck comes
//! from the LLVM installation (on PATH, or LLVM_BINDIR).

use std::path::{Path, PathBuf};
use std::process::Command;

fn mlir_files(dir: &Path, out: &mut Vec<PathBuf>) {
    for entry in std::fs::read_dir(dir).unwrap() {
        let p = entry.unwrap().path();
        if p.is_dir() {
            mlir_files(&p, out);
        } else if p.extension().is_some_and(|e| e == "mlir") {
            out.push(p);
        }
    }
}

fn filecheck() -> String {
    if let Ok(p) = std::env::var("FILECHECK") {
        return p;
    }
    for c in ["FileCheck-23", "FileCheck"] {
        if Command::new(c)
            .arg("--version")
            .output()
            .is_ok_and(|o| o.status.success())
        {
            return c.into();
        }
    }
    let bindir = Command::new("llvm-config-23")
        .arg("--bindir")
        .output()
        .map(|o| String::from_utf8_lossy(&o.stdout).trim().to_string())
        .unwrap_or_default();
    format!("{bindir}/FileCheck")
}

#[test]
fn mlir_filecheck_suite() {
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/mlir");
    let mut files = Vec::new();
    mlir_files(&root, &mut files);
    files.sort();
    assert!(!files.is_empty(), "no .mlir tests found");
    let opt = env!("CARGO_BIN_EXE_tsllvm-opt");
    let fc = filecheck();
    let mut failures = Vec::new();
    let mut runs = 0;
    for file in &files {
        let text = std::fs::read_to_string(file).unwrap();
        for line in text.lines() {
            let Some(cmd) = line.trim_start().strip_prefix("// RUN:") else {
                continue;
            };
            runs += 1;
            let cmd = cmd
                .replace("%s", &file.display().to_string())
                .replace("tsllvm-opt", opt)
                .replace("FileCheck", &fc);
            let out = Command::new("bash")
                .args(["-o", "pipefail", "-c", &cmd])
                .output()
                .unwrap();
            if !out.status.success() {
                failures.push(format!(
                    "FAIL {}\n  $ {cmd}\n{}{}",
                    file.strip_prefix(&root).unwrap().display(),
                    String::from_utf8_lossy(&out.stdout),
                    String::from_utf8_lossy(&out.stderr)
                ));
            }
        }
    }
    assert!(
        failures.is_empty(),
        "{}/{runs} RUN lines failed:\n{}",
        failures.len(),
        failures.join("\n")
    );
    eprintln!(
        "filecheck: {runs} RUN lines in {} files passed",
        files.len()
    );
}
