//! Frontend: OXC parsing + source-type handling + error rendering.

use anyhow::{anyhow, Result};
use oxc_allocator::Allocator;
use oxc_parser::Parser;
use oxc_span::SourceType;

/// Error type surfaced when parsing fails.
#[derive(Debug)]
pub struct ParseError {
    pub message: String,
}

impl std::fmt::Display for ParseError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "parse error: {}", self.message)
    }
}

impl std::error::Error for ParseError {}

/// Guess a [`SourceType`] from a file path, defaulting to strict TS.
#[must_use]
pub fn source_type_for_path(path: &str) -> SourceType {
    SourceType::from_path(path).unwrap_or_else(|_| SourceType::ts())
}

/// Parse `source` as TypeScript (or by `path` extension) and run `f`
/// while the arena is alive.
pub fn with_program<T>(
    source: &str,
    path: &str,
    f: impl for<'a> FnOnce(oxc_ast::ast::Program<'a>, &[oxc_diagnostics::OxcDiagnostic]) -> Result<T>,
) -> Result<T> {
    let allocator = Allocator::default();
    let source_type = source_type_for_path(path);
    let ret = Parser::new(&allocator, source, source_type).parse();
    if ret.fatal_error && ret.program.body.is_empty() {
        let first = ret
            .diagnostics
            .first()
            .map_or_else(|| "unknown parse error".to_string(), |d| format!("{d:?}"));
        return Err(anyhow!(ParseError { message: first }));
    }
    f(ret.program, &ret.diagnostics)
}

/// Convenience wrapper when the caller only needs error checking and
/// does codegen inline (see [`crate::Compiler::compile_source`]).
pub fn parse_program<'a>(
    allocator: &'a Allocator,
    source: &'a str,
    source_type: SourceType,
) -> (
    oxc_ast::ast::Program<'a>,
    Vec<oxc_diagnostics::OxcDiagnostic>,
) {
    let ret = Parser::new(allocator, source, source_type).parse();
    (ret.program, ret.diagnostics.into_iter().collect())
}

/// Render OXC diagnostics to a single string (fallback Debug format).
#[must_use]
pub fn render_diagnostics(errors: &[oxc_diagnostics::OxcDiagnostic]) -> String {
    errors
        .iter()
        .map(|e| format!("{e:?}"))
        .collect::<Vec<_>>()
        .join("\n")
}
