//! Frontend inspection and lowering to dyn MLIR.

use std::path::{Path, PathBuf};

use super::{BuildError, BuildOptions, BuildStage, write};

pub(super) struct Outputs {
    pub tokens: Option<PathBuf>,
    pub ast: Option<PathBuf>,
    pub header: Option<PathBuf>,
}

pub(super) fn compile(
    input: &Path,
    source: &str,
    opts: &BuildOptions,
    lower: bool,
    outputs: Outputs,
) -> Result<String, BuildError> {
    if outputs.tokens.is_some() || outputs.ast.is_some() {
        let views = tsllvm_frontend::inspect(
            input,
            source,
            opts.script,
            outputs.tokens.is_some(),
            outputs.ast.is_some(),
        )
        .map_err(|errors| diagnostics(input, errors))?;
        for (path, view) in [(outputs.tokens, views.tokens), (outputs.ast, views.ast)] {
            if let (Some(path), Some(view)) = (path, view) {
                write(&path, &view)?;
            }
        }
    }
    if !lower {
        return Ok(String::new());
    }
    if opts.codegen.verbose {
        eprintln!("tsllvm: compile {} to dyn MLIR", input.display());
    }
    if opts.kind.is_library() {
        let (mlir, header) = tsllvm_frontend::compile_library(input, source, &opts.link.ffi_paths)
            .map_err(|errors| diagnostics(input, errors))?;
        if let Some(path) = outputs.header {
            write(&path, &header)?;
        }
        return Ok(mlir);
    }
    if opts.script {
        tsllvm_frontend::compile_script_to_mlir(input, source, opts.test262_host)
    } else {
        tsllvm_frontend::compile_with_module_image(
            input,
            source,
            &opts.link.ffi_paths,
            opts.test262_host,
            opts.module_image,
        )
    }
    .map_err(|errors| diagnostics(input, errors))
}

fn diagnostics(input: &Path, errors: Vec<String>) -> BuildError {
    let message = if errors.is_empty() {
        format!("{}: error[TSL1001]: parsing failed", input.display())
    } else {
        errors.join("\n")
    };
    BuildStage::Frontend.error(message)
}
