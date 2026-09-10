//! `tsllvm` CLI: strict-TS-subset → LLVM IR → object → executable.
//!
//! Examples:
//! ```sh
//! tsllvm run examples/basic.ts
//! tsllvm build examples/basic.ts -o /tmp/basic --emit-llvm
//! tsllvm build examples/typed.ts -O3 --explain-types
//! ```

use std::{fs, path::PathBuf};

use anyhow::{Context as _, Result};
use clap::{Parser, Subcommand, ValueEnum};
use inkwell::OptimizationLevel;

use tsllvm::{Compiler, codegen::OptLevel};

#[derive(Debug, Parser)]
#[command(name = "tsllvm", version, about = "Strict TS subset → native code (OXC + Inkwell/LLVM)")]
struct Cli {
    #[command(subcommand)]
    cmd: Cmd,
}

#[derive(Debug, Subcommand)]
enum Cmd {
    /// Print LLVM IR for a file without emitting binaries.
    Check {
        file: PathBuf,
        #[arg(long)]
        explain_types: bool,
    },
    /// Compile to a native executable (via object file + cc).
    Build {
        file: PathBuf,
        #[arg(short, long, default_value = "a.out")]
        out: PathBuf,
        #[arg(long)]
        emit_llvm: bool,
        #[arg(short = 'O', long, value_enum, default_value = "2")]
        opt: OptArg,
        #[arg(long)]
        explain_types: bool,
    },
    /// Build to a temp dir and immediately execute it.
    Run {
        file: PathBuf,
        #[arg(short = 'O', long, value_enum, default_value = "2")]
        opt: OptArg,
        #[arg(long)]
        explain_types: bool,
    },
}

#[derive(Debug, Clone, Copy, ValueEnum)]
enum OptArg {
    #[value(name = "0")]
    O0,
    #[value(name = "1")]
    O1,
    #[value(name = "2")]
    O2,
    #[value(name = "3")]
    O3,
}

impl OptArg {
    const fn to_opt_level(self) -> OptLevel {
        match self {
            Self::O0 => OptLevel::None,
            Self::O1 => OptLevel::Less,
            Self::O2 => OptLevel::Default,
            Self::O3 => OptLevel::Aggressive,
        }
    }

    const fn to_inkwell(self) -> OptimizationLevel {
        match self {
            Self::O0 => OptimizationLevel::None,
            Self::O1 => OptimizationLevel::Less,
            Self::O2 => OptimizationLevel::Default,
            Self::O3 => OptimizationLevel::Aggressive,
        }
    }
}

fn main() -> Result<()> {
    let cli = Cli::parse();
    match cli.cmd {
        Cmd::Check { file, explain_types } => {
            let compiler = Compiler::new(OptLevel::Default, explain_types);
            let out = compiler.compile_entry(&file.to_string_lossy(), None)?;
            println!("{}", out.llvm_ir);
            for w in &out.warnings {
                eprintln!("[parse warning]\n{w}");
            }
            if explain_types {
                eprintln!("-- type decisions --");
                for n in &out.type_notes {
                    eprintln!("{} : {} → {}", n.binding, n.declared.llvm_mnemonic(), n.decision);
                }
                if !out.prune_notes.is_empty() {
                    eprintln!("-- pruning / folding --");
                    for n in &out.prune_notes {
                        eprintln!("{n}");
                    }
                }
            }
            Ok(())
        }
        Cmd::Build {
            file,
            out,
            emit_llvm,
            opt,
            explain_types,
        } => build(&file, &out, emit_llvm, opt, explain_types),
        Cmd::Run { file, opt, explain_types } => {
            let dir = tempfile::tempdir().context("tempdir")?;
            let exe = dir.path().join("tsllvm-run");
            build(&file, &exe, false, opt, explain_types)?;
            let status = std::process::Command::new(&exe)
                .status()
                .with_context(|| format!("exec {}", exe.display()))?;
            if !status.success() {
                anyhow::bail!("program exited with {status}");
            }
            Ok(())
        }
    }
}

fn build(
    file: &std::path::Path,
    out_exe: &std::path::Path,
    emit_llvm: bool,
    opt: OptArg,
    explain_types: bool,
) -> Result<()> {
    let dir = tempfile::tempdir().context("tempdir")?;
    let obj = dir.path().join("out.o");
    let obj_str = obj.to_string_lossy().into_owned();
    let compiler = Compiler::new(opt.to_opt_level(), explain_types);
    let compiled = compiler.compile_entry(
        &file.to_string_lossy(),
        Some((&obj_str, opt.to_inkwell())),
    )?;

    for w in &compiled.warnings {
        eprintln!("[parse warning]\n{w}");
    }
    if explain_types {
        eprintln!("-- type decisions --");
        for n in &compiled.type_notes {
            eprintln!("{} : {} → {}", n.binding, n.declared.llvm_mnemonic(), n.decision);
        }
        if !compiled.prune_notes.is_empty() {
            eprintln!("-- pruning / folding --");
            for n in &compiled.prune_notes {
                eprintln!("{n}");
            }
        }
    }

    if emit_llvm {
        let ll = out_exe.with_extension("ll");
        fs::write(&ll, &compiled.llvm_ir)
            .with_context(|| format!("write {}", ll.display()))?;
        eprintln!("LLVM IR → {}", ll.display());
    }

    let out_str = out_exe.to_string_lossy().into_owned();
    if let Some(parent) = out_exe.parent() {
        if !parent.as_os_str().is_empty() {
            fs::create_dir_all(parent).with_context(|| {
                format!("create dir {}", parent.display())
            })?;
        }
    }
    tsllvm::optimizer::link_executable(&obj_str, &out_str)?;
    eprintln!("exe → {}", out_exe.display());
    Ok(())
}
