use std::{env, path::PathBuf, process::Command};

pub const LLVM_MAJOR: &str = "23";

pub fn llvm_config() -> String {
    if let Ok(p) = env::var("LLVM_CONFIG") {
        return p;
    }
    for c in ["llvm-config-23", "llvm-config"] {
        if Command::new(c)
            .arg("--version")
            .output()
            .is_ok_and(|o| o.status.success())
        {
            return c.to_string();
        }
    }
    panic!("llvm-config not found: install LLVM/MLIR {LLVM_MAJOR} or set LLVM_CONFIG");
}

pub fn query(cfg: &str, args: &[&str]) -> String {
    let out = Command::new(cfg)
        .args(args)
        .output()
        .expect("run llvm-config");
    assert!(out.status.success(), "llvm-config {args:?} failed");
    String::from_utf8(out.stdout).unwrap().trim().to_string()
}

pub fn clang(bindir: impl FnOnce() -> PathBuf) -> PathBuf {
    env::var_os("TSLLVM_CLANG")
        .map(PathBuf::from)
        .unwrap_or_else(|| bindir().join("clang"))
}
