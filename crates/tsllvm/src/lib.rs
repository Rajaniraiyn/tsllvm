//! tsllvm front end: parsing, early errors, and lowering to the `dyn` dialect.

pub mod codegen;
mod diagnostics;
#[cfg(feature = "backend")]
pub mod driver;
mod hints;
mod intrinsic_registry;
mod modules;
#[cfg(any(feature = "backend", test))]
mod source_inspection;

use diagnostics::LineIndex;
use oxc_allocator::Allocator;
use oxc_parser::{ParseOptions, Parser, ParserReturn};
use oxc_semantic::{SemanticBuilder, SemanticBuilderReturn};
use oxc_span::SourceType;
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

fn source_type(path: &Path, module: bool) -> SourceType {
    let ext = path.extension().and_then(|e| e.to_str());
    match ext {
        Some("ts" | "mts" | "cts" | "tsx") => {
            let st = SourceType::from_path(path).unwrap_or_default();
            if module { st.with_module(true) } else { st }
        }
        Some("mjs") => SourceType::mjs(),
        _ if module => SourceType::mjs(),
        Some("cjs") => SourceType::cjs(),
        _ => SourceType::script(),
    }
}

fn parse<'a>(
    allocator: &'a Allocator,
    path: &Path,
    text: &'a str,
    module: bool,
) -> ParserReturn<'a> {
    parse_as(allocator, text, source_type(path, module))
}

fn parse_as<'a>(allocator: &'a Allocator, text: &'a str, kind: SourceType) -> ParserReturn<'a> {
    let options = parse_options();
    let mut parsed = Parser::new(allocator, text, kind)
        .with_options(options)
        .parse();
    if !parsed.fatal_error
        && parsed.diagnostics.is_empty()
        && text.contains("if")
        && text.contains("function")
    {
        codegen::normalize_if_functions(&mut parsed.program, allocator);
    }
    parsed
}

fn parse_options() -> ParseOptions {
    ParseOptions {
        // Validate RegExp literal patterns and flags (early errors, ECMA-262 22.2.1.1).
        parse_regular_expression: true,
        ..ParseOptions::default()
    }
}

fn analyze<'a>(parsed: &'a ParserReturn<'a>) -> SemanticBuilderReturn<'a> {
    analyze_program(&parsed.program)
}

fn analyze_program<'a>(program: &'a oxc_ast::ast::Program<'a>) -> SemanticBuilderReturn<'a> {
    SemanticBuilder::new()
        .with_check_syntax_error(true)
        .build(program)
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
    modules::compile(path, source, &[], false)
}

#[cfg(feature = "backend")]
pub(crate) fn compile_script_to_mlir(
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
    codegen::emit_module_with_hints(
        &parsed.program,
        semantic.semantic.scoping(),
        hints::Hints::Off,
        path,
        test262_host,
        None,
        entry_path,
    )
    .map_err(|e| {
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
