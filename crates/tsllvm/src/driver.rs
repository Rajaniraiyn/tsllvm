//! Build pipeline: source -> dyn MLIR -> LLVM dialect -> LLVM IR -> native.
//!
//! The runtime ships inside this binary and is compiled together with the
//! program under LTO, so its fast paths inline into generated code.

use std::path::{Path, PathBuf};
use std::process::Command;

const RUNTIME_C: &str = include_str!("../../../runtime/tsllvm_rt.c");
const RUNTIME_H: &str = include_str!("../../../runtime/tsllvm_rt.h");

/// External tools, overridable via environment variables.
pub struct Toolchain {
    pub opt: PathBuf,
    pub translate: PathBuf,
    pub cc: PathBuf,
}

fn find_tool(var: &str, candidates: &[&str]) -> Result<PathBuf, String> {
    if let Some(p) = std::env::var_os(var) {
        return Ok(PathBuf::from(p));
    }
    let path = std::env::var_os("PATH").unwrap_or_default();
    for c in candidates {
        for dir in std::env::split_paths(&path) {
            let p = dir.join(c);
            if p.is_file() {
                return Ok(p);
            }
        }
    }
    Err(format!(
        "cannot find {} (set {var})",
        candidates.join(" or ")
    ))
}

impl Toolchain {
    pub fn discover() -> Result<Self, String> {
        Ok(Self {
            opt: find_tool("TSLLVM_OPT", &["tsllvm-opt"])?,
            translate: find_tool(
                "TSLLVM_MLIR_TRANSLATE",
                &["mlir-translate-23", "mlir-translate"],
            )?,
            cc: find_tool("TSLLVM_CC", &["clang-23", "clang"])?,
        })
    }
}

fn run(cmd: &mut Command) -> Result<(), String> {
    let out = cmd
        .output()
        .map_err(|e| format!("{:?}: {e}", cmd.get_program()))?;
    if !out.status.success() {
        return Err(format!(
            "{} failed ({}):\n{}",
            Path::new(cmd.get_program()).display(),
            out.status,
            String::from_utf8_lossy(&out.stderr)
        ));
    }
    Ok(())
}

/// A scratch directory removed on drop unless `keep` is set.
pub struct Scratch {
    pub dir: PathBuf,
    keep: bool,
}

impl Scratch {
    pub fn new(keep: Option<&Path>) -> Result<Self, String> {
        let (dir, keep) = match keep {
            Some(d) => (d.to_path_buf(), true),
            None => {
                let nanos = std::time::SystemTime::now()
                    .duration_since(std::time::UNIX_EPOCH)
                    .map(|d| d.as_nanos())
                    .unwrap_or(0);
                (
                    std::env::temp_dir().join(format!("tsllvm-{}-{nanos}", std::process::id())),
                    false,
                )
            }
        };
        std::fs::create_dir_all(&dir).map_err(|e| format!("{}: {e}", dir.display()))?;
        Ok(Self { dir, keep })
    }
}

impl Drop for Scratch {
    fn drop(&mut self) {
        if !self.keep {
            let _ = std::fs::remove_dir_all(&self.dir);
        }
    }
}

pub struct BuildOptions<'p> {
    pub opt_level: &'p str,
    pub keep_temps: Option<&'p Path>,
}

impl Default for BuildOptions<'_> {
    fn default() -> Self {
        Self {
            opt_level: "-O2",
            keep_temps: None,
        }
    }
}

/// Compile `input` to a native executable at `output`.
pub fn build(input: &Path, output: &Path, opts: &BuildOptions<'_>) -> Result<(), String> {
    let source = std::fs::read_to_string(input).map_err(|e| format!("{}: {e}", input.display()))?;
    let mlir = crate::compile_to_mlir(input, &source).map_err(|errs| errs.join("\n"))?;
    let tools = Toolchain::discover()?;
    let scratch = Scratch::new(opts.keep_temps)?;
    let d = &scratch.dir;
    let write = |name: &str, text: &str| {
        std::fs::write(d.join(name), text).map_err(|e| format!("{name}: {e}"))
    };
    write("program.mlir", &mlir)?;
    write("tsllvm_rt.c", RUNTIME_C)?;
    write("tsllvm_rt.h", RUNTIME_H)?;

    run(Command::new(&tools.opt)
        .arg(d.join("program.mlir"))
        .args(["--canonicalize", "--cse", "--tsllvm-lower-to-llvm", "-o"])
        .arg(d.join("program.llvm.mlir")))?;
    run(Command::new(&tools.translate)
        .arg("--mlir-to-llvmir")
        .arg(d.join("program.llvm.mlir"))
        .arg("-o")
        .arg(d.join("program.ll")))?;
    run(Command::new(&tools.cc)
        .arg(opts.opt_level)
        .args(["-flto", "-fuse-ld=lld", "-Wno-override-module", "-w"])
        .arg(d.join("program.ll"))
        .arg(d.join("tsllvm_rt.c"))
        .arg("-o")
        .arg(output)
        .arg("-lm"))?;
    Ok(())
}
