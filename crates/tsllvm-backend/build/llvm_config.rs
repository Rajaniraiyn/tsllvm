use std::{
    env,
    path::{Path, PathBuf},
    process::{Command, Stdio},
};

pub const LLVM_MAJOR: &str = "23";

pub fn llvm_config() -> String {
    if let Some(p) = env::var("LLVM_CONFIG").ok().filter(|p| !p.is_empty()) {
        return p;
    }
    for c in ["llvm-config", "llvm-config-23"] {
        if Command::new(c)
            .arg("--version")
            .stderr(Stdio::inherit())
            .output()
            .is_ok_and(|out| {
                out.status.success()
                    && String::from_utf8_lossy(&out.stdout)
                        .trim()
                        .split('.')
                        .next()
                        == Some(LLVM_MAJOR)
            })
        {
            return c.to_string();
        }
    }
    panic!(
        "llvm-config for LLVM {LLVM_MAJOR} unavailable. Run `mise run build` or set LLVM_CONFIG."
    );
}

pub fn query(cfg: &str, args: &[&str]) -> String {
    let out = Command::new(cfg)
        .args(args)
        .output()
        .expect("run llvm-config");
    assert!(out.status.success(), "llvm-config {args:?} failed");
    String::from_utf8(out.stdout).unwrap().trim().to_string()
}

/// Clang beside `llvm-config` (distro and Homebrew layouts), else `clang-23` on PATH.
pub fn clang(bindir: &Path) -> PathBuf {
    let clang = bindir.join("clang");
    if clang.is_file() {
        clang
    } else {
        PathBuf::from("clang-23")
    }
}

pub struct Installation {
    pub cfg: String,
    pub version: String,
    pub bindir: PathBuf,
    pub includedir: String,
    pub libdir: String,
    pub cxxflags: String,
}

pub fn discover() -> Installation {
    let cfg = llvm_config();
    let version = query(&cfg, &["--version"]);
    assert_eq!(
        version.split('.').next(),
        Some(LLVM_MAJOR),
        "tsllvm needs LLVM {LLVM_MAJOR}, found {version}"
    );
    let bindir = PathBuf::from(query(&cfg, &["--bindir"]));
    let includedir = query(&cfg, &["--includedir"]);
    let libdir = query(&cfg, &["--libdir"]);
    let cxxflags = query(&cfg, &["--cxxflags"]);

    Installation {
        cfg,
        version,
        bindir,
        includedir,
        libdir,
        cxxflags,
    }
}
