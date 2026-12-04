//! The disk module's selected parse and binding table, shared by discovery and emission.

use oxc_allocator::Allocator;
use oxc_ast::ast::Program;
use oxc_parser::ParserReturn;
use oxc_semantic::Scoping;
use oxc_span::{SourceType, Span};

use super::{commonjs, requests, resolution::File};
use crate::diagnostics::first_label_span;
use crate::parse::{analyze_program, parse_as, source_type};

pub(crate) struct Syntax<'a> {
    pub program: &'a Program<'a>,
    pub scoping: Scoping,
}

pub(super) struct SyntaxError {
    pub span: Span,
    pub message: String,
}

type Parsed<'a> = Result<Syntax<'a>, SyntaxError>;

impl<'a> Syntax<'a> {
    pub(super) fn parse(arena: &'a Allocator, text: &'a str, kind: SourceType) -> Parsed<'a> {
        Self::bind(arena, parse_as(arena, text, kind))
    }

    fn bind(arena: &'a Allocator, parsed: ParserReturn<'a>) -> Parsed<'a> {
        if let Some(e) = parsed.diagnostics.first() {
            let start = first_label_span(&e.labels).start;
            return Err(SyntaxError {
                span: Span::new(start, start),
                message: e.to_string(),
            });
        }
        let parsed = arena.alloc(parsed.program);
        let semantic = analyze_program(parsed);
        if let Some(e) = semantic.diagnostics.first() {
            let start = first_label_span(&e.labels).start;
            return Err(SyntaxError {
                span: Span::new(start, start),
                message: e.to_string(),
            });
        }
        Ok(Self {
            program: parsed,
            scoping: semantic.semantic.into_scoping(),
        })
    }
}

/// Explicit formats only need parsing when the file is loaded. For syntax
/// detection, keep the selected goal's parse (including any diagnostic).
pub(super) fn goal<'a>(
    arena: &'a Allocator,
    file: &File,
    text: &'a str,
) -> Result<(SourceType, Option<Parsed<'a>>), String> {
    let extension = file.path.extension().and_then(|ext| ext.to_str());
    let module = match extension {
        Some("mjs" | "mts") => Some(true),
        Some("cjs" | "cts" | "json") => Some(false),
        Some("js" | "ts") | None => file.package_type()?,
        Some(ext) => return Err(format!("not supported yet: module extension `.{ext}`")),
    };
    if matches!(extension, Some("ts" | "mts" | "cts"))
        && file
            .path
            .components()
            .any(|part| part.as_os_str() == "node_modules")
    {
        return Err("ERR_UNSUPPORTED_NODE_MODULES_TYPE_STRIPPING".into());
    }
    let kind = source_type(&file.path, false);
    let commonjs_kind = kind.with_commonjs(true);
    let module_kind = kind.with_module(true);
    if let Some(module) = module {
        return Ok((if module { module_kind } else { commonjs_kind }, None));
    }

    let commonjs = parse_as(arena, text, commonjs_kind);
    // Oxc accepts module declarations under the CommonJS TypeScript goal.
    // Node detects the format after type stripping.
    if kind.is_typescript() && requests::has_runtime_module_syntax(&commonjs.program) {
        return Ok((module_kind, None));
    }
    let commonjs = Syntax::bind(arena, commonjs);
    if !commonjs
        .as_ref()
        .is_ok_and(|syntax| commonjs::wrapper_lexical_declaration(&syntax.scoping).is_none())
    {
        let module = Syntax::parse(arena, text, module_kind);
        if module.is_ok()
            || parse_as(&Allocator::default(), text, kind.with_unambiguous(true))
                .program
                .source_type
                .is_module()
        {
            return Ok((module_kind, Some(module)));
        }
    }
    Ok((commonjs_kind, Some(commonjs)))
}
