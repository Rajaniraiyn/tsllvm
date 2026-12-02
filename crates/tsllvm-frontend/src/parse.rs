//! Goal selection, parsing with Annex B normalization, and semantic analysis.

use oxc_allocator::{Allocator, Box as ArenaBox, Dummy, ReplaceWith};
use oxc_ast::ast::*;
use oxc_ast_visit::{VisitMut, walk_mut};
use oxc_parser::{ParseOptions, Parser, ParserReturn};
use oxc_semantic::{SemanticBuilder, SemanticBuilderReturn};
use oxc_span::{GetSpan, SourceType};
use oxc_syntax::scope::ScopeFlags;
use std::path::Path;

pub(crate) fn source_type(path: &Path, module: bool) -> SourceType {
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

pub(crate) fn parse<'a>(
    allocator: &'a Allocator,
    path: &Path,
    text: &'a str,
    module: bool,
) -> ParserReturn<'a> {
    parse_as(allocator, text, source_type(path, module))
}

pub(crate) fn parse_as<'a>(
    allocator: &'a Allocator,
    text: &'a str,
    kind: SourceType,
) -> ParserReturn<'a> {
    let options = parse_options();
    let mut parsed = Parser::new(allocator, text, kind)
        .with_options(options)
        .parse();
    if !parsed.fatal_error
        && parsed.diagnostics.is_empty()
        && text.contains("if")
        && text.contains("function")
    {
        normalize_if_functions(&mut parsed.program, allocator);
    }
    parsed
}

pub(crate) fn parse_options() -> ParseOptions {
    ParseOptions {
        // Validate RegExp literal patterns and flags (early errors, ECMA-262 22.2.1.1).
        parse_regular_expression: true,
        ..ParseOptions::default()
    }
}

pub(crate) fn analyze<'a>(parsed: &'a ParserReturn<'a>) -> SemanticBuilderReturn<'a> {
    analyze_program(&parsed.program)
}

pub(crate) fn analyze_program<'a>(
    program: &'a oxc_ast::ast::Program<'a>,
) -> SemanticBuilderReturn<'a> {
    SemanticBuilder::new()
        .with_check_syntax_error(true)
        .build(program)
}

pub(crate) fn normalize_if_functions<'a>(program: &mut Program<'a>, arena: &'a Allocator) {
    if program.source_type.is_module()
        || program.source_type.is_typescript()
        || program.directives.iter().any(Directive::is_use_strict)
    {
        return;
    }
    IfFunctions { arena }.visit_program(program);
}

struct IfFunctions<'a> {
    arena: &'a Allocator,
}

impl<'a> IfFunctions<'a> {
    fn wrap(&self, statement: &mut Statement<'a>) {
        if matches!(statement, Statement::FunctionDeclaration(f) if !f.r#async && !f.generator) {
            // Annex B.3.3 treats a bare declaration as a one-statement Block.
            statement.replace_with(|declaration| {
                let mut block = BlockStatement::dummy(self.arena);
                block.span = declaration.span();
                block.body.push(declaration);
                Statement::BlockStatement(ArenaBox::new_in(block, &self.arena))
            });
        }
    }
}

impl<'a> VisitMut<'a> for IfFunctions<'a> {
    fn visit_if_statement(&mut self, statement: &mut IfStatement<'a>) {
        self.wrap(&mut statement.consequent);
        if let Some(otherwise) = &mut statement.alternate {
            self.wrap(otherwise);
        }
        walk_mut::walk_if_statement(self, statement);
    }

    fn visit_function(&mut self, function: &mut Function<'a>, flags: ScopeFlags) {
        if !function
            .body
            .as_ref()
            .is_some_and(|body| body.directives.iter().any(Directive::is_use_strict))
        {
            walk_mut::walk_function(self, function, flags);
        }
    }

    fn visit_arrow_function_expression(&mut self, function: &mut ArrowFunctionExpression<'a>) {
        if !matches!(&function.body, ArrowFunctionBody::FunctionBody(body)
            if body.directives.iter().any(Directive::is_use_strict))
        {
            walk_mut::walk_arrow_function_expression(self, function);
        }
    }

    fn visit_class(&mut self, _: &mut Class<'a>) {
        // The entire class definition is strict code.
    }
}
