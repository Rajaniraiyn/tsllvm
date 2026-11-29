//! Build pipeline: source -> dyn MLIR -> (in-process) LLVM -> object -> link.
//!
//! Code generation happens in this process through `tsllvm-backend`; the
//! only external tool is the system C compiler driver used as the linker.

use std::path::{Path, PathBuf};
use std::process::Command;
pub use tsllvm_backend::ValueEncoding;

/// A scratch directory removed on drop unless kept for debugging.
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
                let dir =
                    std::env::temp_dir().join(format!("tsllvm-{}-{nanos}", std::process::id()));
                (dir, false)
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
    pub opt_level: u8,
    pub value_encoding: ValueEncoding,
    /// Keep program.mlir, program.ll and program.o here.
    pub keep_temps: Option<&'p Path>,
}

impl Default for BuildOptions<'_> {
    fn default() -> Self {
        Self {
            opt_level: 2,
            value_encoding: ValueEncoding::default(),
            keep_temps: None,
        }
    }
}

/// Compile `input` to a native executable at `output`.
pub fn build(input: &Path, output: &Path, opts: &BuildOptions<'_>) -> Result<(), String> {
    let source = std::fs::read_to_string(input).map_err(|e| format!("{}: {e}", input.display()))?;
    let mlir = crate::compile_to_mlir(input, &source).map_err(|errs| errs.join("\n"))?;
    let scratch = Scratch::new(opts.keep_temps)?;
    let obj = scratch.dir.join("program.o");
    let ll = opts.keep_temps.map(|_| scratch.dir.join("program.ll"));
    if opts.keep_temps.is_some() {
        std::fs::write(scratch.dir.join("program.mlir"), &mlir).map_err(|e| e.to_string())?;
    }
    tsllvm_backend::compile_to_object_with_encoding(
        &mlir,
        opts.opt_level,
        opts.value_encoding,
        &obj,
        ll.as_deref(),
    )?;

    let cc = std::env::var_os("TSLLVM_CC").unwrap_or_else(|| "cc".into());
    let out = Command::new(&cc)
        .arg(&obj)
        .arg("-o")
        .arg(output)
        .arg("-lm")
        .output()
        .map_err(|e| format!("{}: {e}", Path::new(&cc).display()))?;
    if !out.status.success() {
        return Err(format!(
            "link failed:\n{}",
            String::from_utf8_lossy(&out.stderr)
        ));
    }
    Ok(())
}
