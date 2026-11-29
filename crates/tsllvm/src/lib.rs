//! tsllvm front end: parsing and early errors.

use oxc_allocator::Allocator;
use oxc_parser::{ParseOptions, Parser};
use oxc_semantic::SemanticBuilder;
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

/// Parse `source` and run early-error checks. Never panics on malformed input.
pub fn check(path: &Path, source: &str, mode: ParseMode) -> ParseOutcome {
    let owned;
    let text = if mode.strict {
        owned = format!("\"use strict\";\n{source}");
        owned.as_str()
    } else {
        source
    };

    let is_ts = matches!(
        path.extension().and_then(|e| e.to_str()),
        Some("ts" | "mts" | "cts" | "tsx")
    );
    let source_type = if is_ts {
        SourceType::from_path(path).unwrap_or_default()
    } else if mode.module {
        SourceType::mjs()
    } else {
        SourceType::script()
    };
    let source_type = if is_ts {
        source_type.with_module(mode.module || source_type.is_module())
    } else {
        source_type
    };

    let allocator = Allocator::default();
    let options = ParseOptions {
        // Validate RegExp literal patterns and flags (early errors, ECMA-262 22.2.1.1).
        parse_regular_expression: true,
        ..ParseOptions::default()
    };
    let parsed = Parser::new(&allocator, text, source_type)
        .with_options(options)
        .parse();
    let mut errors: Vec<String> = parsed.diagnostics.iter().map(|e| e.to_string()).collect();
    if !parsed.fatal_error {
        let semantic = SemanticBuilder::new()
            .with_check_syntax_error(true)
            .build(&parsed.program);
        errors.extend(semantic.diagnostics.iter().map(|e| e.to_string()));
    }
    ParseOutcome {
        ok: errors.is_empty() && !parsed.fatal_error,
        errors,
    }
}
