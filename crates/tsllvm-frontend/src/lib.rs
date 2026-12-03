//! tsllvm front end: parsing, early errors, and lowering to the `dyn` dialect.

#[macro_use]
mod dyn_ops;

mod analysis;
mod codegen;
mod diagnostics;
mod hints;
mod intrinsic_registry;
mod modules;
mod parse;
mod source_inspection;

pub use source_inspection::{SourceViews, inspect};

use diagnostics::LineIndex;
use oxc_allocator::Allocator;
use oxc_parser::ParserReturn;
use oxc_semantic::SemanticBuilderReturn;
use oxc_span::SourceType;
use parse::{analyze, parse, parse_as, source_type};
use serde::{Deserialize, Serialize};
use std::path::Path;

/// How a source file is goal-parsed (ECMA-262 Script vs Module), plus strictness.
#[derive(Debug, Clone, Copy, Default, Deserialize)]
pub struct ParseMode {
    #[serde(default)]
    pub module: bool,
    /// Prepend a `"use strict";` directive (test262 `onlyStrict`).
    #[serde(default)]
    pub strict: bool,
}

#[derive(Debug, Serialize)]
pub struct ParseOutcome {
    pub ok: bool,
    /// Syntax errors and early errors, as rendered messages.
    pub errors: Vec<String>,
}

/// Parse `source` and run early-error checks. Never panics on malformed input.
pub fn check(path: &Path, source: &str, mode: ParseMode) -> ParseOutcome {
    const STRICT_PREFIX: &str = "\"use strict\";\n";
    let owned;
    let text = if mode.strict {
        owned = format!("{STRICT_PREFIX}{source}");
        owned.as_str()
    } else {
        source
    };
    let lines = std::cell::OnceCell::new();
    let render = |offset: u32, message: &str| {
        let prefix = if mode.strict { STRICT_PREFIX.len() } else { 0 };
        lines.get_or_init(|| LineIndex::new(source)).render(
            path,
            source,
            (offset as usize).saturating_sub(prefix),
            "TSL1001",
            message,
        )
    };
    let allocator = Allocator::default();
    let parsed = parse(&allocator, path, text, mode.module);
    let mut errors: Vec<String> = parsed
        .diagnostics
        .iter()
        .map(|e| {
            render(
                e.labels.first().map_or(0, |label| label.offset()),
                &e.to_string(),
            )
        })
        .collect();
    if !parsed.fatal_error {
        let semantic = analyze(&parsed);
        errors.extend(semantic.diagnostics.iter().map(|e| {
            render(
                e.labels.first().map_or(0, |label| label.offset()),
                &e.to_string(),
            )
        }));
    }
    ParseOutcome {
        ok: errors.is_empty() && !parsed.fatal_error,
        errors,
    }
}

/// 1-based line and column (in UTF-8 bytes) of a byte offset.
pub fn line_col(source: &str, offset: u32) -> (usize, usize) {
    LineIndex::new(source).location((offset as usize).min(source.len()))
}

/// Compile a source file to `dyn` dialect MLIR text. Errors are rendered as
/// `path:line:col: error[CODE]: message` followed by a source excerpt.
pub fn compile_to_mlir(path: &Path, source: &str) -> Result<String, Vec<String>> {
    compile_to_mlir_impl(path, source, source_type(path, false), false, None)
}

/// Compile a disk-backed input, using the optional checker requested by TSLLVM_HINTS.
pub fn compile_file_to_mlir(path: &Path, source: &str) -> Result<String, Vec<String>> {
    compile(path, source, &[], false)
}

/// Link a disk-backed entry with its imports and lower the module graph.
pub fn compile(
    path: &Path,
    text: &str,
    ffi_paths: &[String],
    test262_host: bool,
) -> Result<String, Vec<String>> {
    let arena = Allocator::default();
    codegen::emit_graph(
        &modules::load_graph(&arena, path, text, ffi_paths, None)?,
        test262_host,
    )
}

/// Like [`compile`], plus a C header for the entry's exported functions.
pub fn compile_library(
    path: &Path,
    text: &str,
    ffi_paths: &[String],
) -> Result<(String, String), Vec<String>> {
    let arena = Allocator::default();
    codegen::emit_library(&modules::load_graph(&arena, path, text, ffi_paths, None)?)
}

pub fn compile_script_to_mlir(
    path: &Path,
    source: &str,
    test262_host: bool,
) -> Result<String, Vec<String>> {
    let entry = path
        .canonicalize()
        .or_else(|_| std::path::absolute(path))
        .unwrap_or_else(|_| path.to_owned());
    compile_to_mlir_impl(
        path,
        source,
        source_type(path, false).with_script(true),
        test262_host,
        Some(&entry),
    )
}

fn compile_to_mlir_impl(
    path: &Path,
    source: &str,
    goal: SourceType,
    test262_host: bool,
    entry_path: Option<&Path>,
) -> Result<String, Vec<String>> {
    let allocator = Allocator::default();
    let parsed = parse_as(&allocator, source, goal);
    let semantic = validate_parsed(path, source, &parsed)?;
    if entry_path.is_some() && analysis::has_dynamic_import(&parsed.program) {
        let scoping = semantic.semantic.into_scoping();
        let syntax = modules::Syntax {
            program: allocator.alloc(parsed.program),
            scoping,
        };
        let graph = modules::load_graph(&allocator, path, source, &[], Some(syntax))?;
        return codegen::emit_graph(&graph, test262_host);
    }
    let options = codegen::EmitOptions {
        hints: hints::Hints::Off,
        path,
        test262_host,
        commonjs_path: None,
        entry_path,
    };
    codegen::emit_module(&parsed.program, semantic.semantic.scoping(), options).map_err(|e| {
        vec![LineIndex::new(source).render(
            path,
            source,
            e.span.start as usize,
            "TSL1002",
            &e.message,
        )]
    })
}

fn validate_parsed<'a>(
    path: &Path,
    source: &str,
    parsed: &'a ParserReturn<'a>,
) -> Result<SemanticBuilderReturn<'a>, Vec<String>> {
    let lines = std::cell::OnceCell::new();
    let at = |offset: u32, msg: &str| {
        lines.get_or_init(|| LineIndex::new(source)).render(
            path,
            source,
            offset as usize,
            "TSL1001",
            msg,
        )
    };
    let mut errors: Vec<String> = parsed
        .diagnostics
        .iter()
        .map(|e| at(e.labels.first().map_or(0, |l| l.offset()), &e.to_string()))
        .collect();
    if parsed.fatal_error || !errors.is_empty() {
        return Err(errors);
    }
    let semantic = analyze(parsed);
    errors.extend(
        semantic
            .diagnostics
            .iter()
            .map(|e| at(e.labels.first().map_or(0, |l| l.offset()), &e.to_string())),
    );
    if errors.is_empty() {
        Ok(semantic)
    } else {
        Err(errors)
    }
}
