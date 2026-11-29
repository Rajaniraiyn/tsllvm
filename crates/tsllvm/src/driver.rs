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
    pub clang: PathBuf,
    pub llvm_link: PathBuf,
    pub llvm_opt: PathBuf,
    pub llc: PathBuf,
}

fn find_tool(var: &str, candidates: &[&str]) -> Result<PathBuf, String> {
    if let Some(p) = std::env::var_os(var) {
        return Ok(PathBuf::from(p));
    }
    which(candidates).ok_or_else(|| format!("cannot find {} (set {var})", candidates.join(" or ")))
}

fn which(candidates: &[&str]) -> Option<PathBuf> {
    let path = std::env::var_os("PATH").unwrap_or_default();
    candidates.iter().find_map(|c| {
        std::env::split_paths(&path)
            .map(|d| d.join(c))
            .find(|p| p.is_file())
    })
}

impl Toolchain {
    pub fn discover() -> Result<Self, String> {
        Ok(Self {
            opt: find_tool("TSLLVM_OPT", &["tsllvm-opt"])?,
            translate: find_tool(
                "TSLLVM_MLIR_TRANSLATE",
                &["mlir-translate-23", "mlir-translate"],
            )?,
            clang: find_tool("TSLLVM_CLANG", &["clang-23", "clang"])?,
            llvm_link: find_tool("TSLLVM_LLVM_LINK", &["llvm-link-23", "llvm-link"])?,
            llvm_opt: find_tool("TSLLVM_LLVM_OPT", &["opt-23", "opt"])?,
            llc: find_tool("TSLLVM_LLC", &["llc-23", "llc"])?,
        })
    }
}

/// A cross-compilation target given as a Zig target triple
/// (`arch-os[-abi]`, e.g. `aarch64-linux-musl`, `x86_64-macos`,
/// `x86_64-windows-gnu`). Zig provides the target's libc headers and links
/// the final executable; LLVM 23 does all code generation.
#[derive(Debug, Clone)]
pub struct Target {
    pub zig: String,
    pub llvm: String,
}

impl Target {
    pub fn parse(zig_triple: &str) -> Result<Self, String> {
        let parts: Vec<&str> = zig_triple.split('-').collect();
        let (arch, os, abi) = match parts[..] {
            [a, o] => (a, o, None),
            [a, o, b] => (a, o, Some(b)),
            _ => {
                return Err(format!(
                    "bad target '{zig_triple}' (expected arch-os[-abi])"
                ));
            }
        };
        if !matches!(arch, "x86_64" | "aarch64" | "riscv64") {
            return Err(format!(
                "unsupported target arch '{arch}' (64-bit only for now)"
            ));
        }
        let llvm = match (os, abi) {
            ("linux", Some(abi)) => format!("{arch}-unknown-linux-{abi}"),
            ("linux", None) => format!("{arch}-unknown-linux-gnu"),
            ("macos", _) => format!(
                "{}-apple-macosx11.0.0",
                if arch == "aarch64" { "arm64" } else { arch }
            ),
            ("windows", _) => format!("{arch}-w64-windows-gnu"),
            ("freebsd", _) => format!("{arch}-unknown-freebsd"),
            _ => return Err(format!("unsupported target OS '{os}'")),
        };
        Ok(Self {
            zig: zig_triple.to_string(),
            llvm,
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
    /// Cross-compile with Zig as the libc/linker provider. `None` = host.
    pub target: Option<Target>,
}

impl Default for BuildOptions<'_> {
    fn default() -> Self {
        Self {
            opt_level: "-O2",
            keep_temps: None,
            target: None,
        }
    }
}

/// Compile `input` to a native executable at `output`.
///
/// The program and the runtime are merged into one LLVM module, internalized
/// (only `main` stays exported) and optimized together, so runtime fast paths
/// inline into generated code. That's whole-program optimization without
/// depending on linker LTO, which also lets any linker finish the job.
pub fn build(input: &Path, output: &Path, opts: &BuildOptions<'_>) -> Result<(), String> {
    let source = std::fs::read_to_string(input).map_err(|e| format!("{}: {e}", input.display()))?;
    let mlir = crate::compile_to_mlir(input, &source).map_err(|errs| errs.join("\n"))?;
    let tools = Toolchain::discover()?;
    let zig = match &opts.target {
        Some(_) => Some(find_tool("TSLLVM_ZIG", &["zig"])?),
        None => None,
    };
    let scratch = Scratch::new(opts.keep_temps)?;
    let d = &scratch.dir;
    let p = |name: &str| d.join(name);
    let write =
        |name: &str, text: &str| std::fs::write(p(name), text).map_err(|e| format!("{name}: {e}"));
    write("program.mlir", &mlir)?;
    write("tsllvm_rt.c", RUNTIME_C)?;
    write("tsllvm_rt.h", RUNTIME_H)?;

    // 1. dyn -> LLVM dialect -> LLVM IR.
    run(Command::new(&tools.opt)
        .arg(p("program.mlir"))
        .args(["--canonicalize", "--cse", "--tsllvm-lower-to-llvm", "-o"])
        .arg(p("program.llvm.mlir")))?;
    run(Command::new(&tools.translate)
        .arg("--mlir-to-llvmir")
        .arg(p("program.llvm.mlir"))
        .arg("-o")
        .arg(p("program.ll")))?;

    // 2. Runtime -> bitcode for the target. Zig supplies the target's libc
    //    headers through the preprocessor; clang-23 does the compiling.
    let mut rt = Command::new(&tools.clang);
    if let (Some(t), Some(zig)) = (&opts.target, &zig) {
        run(Command::new(zig)
            .args(["cc", "-target", &t.zig, "-E", "-P"])
            .arg(p("tsllvm_rt.c"))
            .arg("-o")
            .arg(p("tsllvm_rt.i")))?;
        rt.arg(format!("--target={}", t.llvm))
            .arg("-x")
            .arg("cpp-output")
            .arg(p("tsllvm_rt.i"));
    } else {
        rt.arg(p("tsllvm_rt.c"));
    }
    run(rt
        .args([opts.opt_level, "-fPIC", "-emit-llvm", "-c", "-w"])
        .arg("-o")
        .arg(p("tsllvm_rt.bc")))?;

    // 3. Merge (runtime first: it carries the target triple and data layout),
    //    internalize, optimize, and emit one object.
    run(Command::new(&tools.llvm_link)
        .arg(p("tsllvm_rt.bc"))
        .arg(p("program.ll"))
        .arg("--suppress-warnings")
        .arg("-o")
        .arg(p("linked.bc")))?;
    let level = opts.opt_level.trim_start_matches("-O");
    run(Command::new(&tools.llvm_opt)
        .arg(format!("-passes=internalize,default<O{level}>"))
        .arg("--internalize-public-api-list=main")
        .arg(p("linked.bc"))
        .arg("-o")
        .arg(p("optimized.bc")))?;
    let mut llc = Command::new(&tools.llc);
    llc.arg(format!("-O{level}"))
        .args(["-filetype=obj", "-relocation-model=pic"]);
    if let Some(t) = &opts.target {
        llc.arg(format!("-mtriple={}", t.llvm));
    }
    run(llc.arg(p("optimized.bc")).arg("-o").arg(p("program.o")))?;

    // 4. Link against the target's libc.
    let mut link = match (&opts.target, &zig) {
        (Some(t), Some(zig)) => {
            let mut c = Command::new(zig);
            c.args(["cc", "-target", &t.zig]);
            c
        }
        _ => {
            let mut c = Command::new(&tools.clang);
            c.arg("-fuse-ld=lld");
            c
        }
    };
    let needs_libm = !matches!(opts.target.as_ref().map(|t| t.zig.as_str()), Some(t) if t.contains("windows") || t.contains("macos"));
    link.arg(p("program.o")).arg("-o").arg(output);
    if needs_libm {
        link.arg("-lm");
    }
    run(&mut link)
}
