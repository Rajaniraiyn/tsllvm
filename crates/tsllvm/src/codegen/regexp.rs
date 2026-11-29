//! Ahead-of-time compilation of ECMAScript RegExp patterns.
use oxc_allocator::Allocator;
use oxc_regular_expression::{ConstructorParser, Options, ast::Pattern};

use super::*;

mod matcher;
mod sets;

#[derive(Default)]
pub(super) struct Regexps {
    functions: Vec<String>,
}

impl Regexps {
    pub(super) fn emit(&self, output: &mut String) {
        for function in &self.functions {
            output.push_str(function);
        }
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn regexp_literal(&mut self, literal: &RegExpLiteral<'_>) -> Result<String> {
        let pattern = literal
            .regex
            .pattern
            .pattern
            .as_ref()
            .ok_or_else(|| CompileError {
                span: literal.span,
                message: "missing parsed RegExp literal".into(),
            })?;
        self.emit_regexp(
            pattern,
            literal.regex.pattern.text.as_str().as_bytes(),
            literal.regex.flags,
        )
    }

    fn emit_regexp(
        &mut self,
        pattern: &Pattern<'_>,
        source: &[u8],
        flags: RegExpFlags,
    ) -> Result<String> {
        let name = format!("tsjs.regexp.{}", self.flow.regexps.functions.len());
        let captures = matcher::Captures::collect(&pattern.body);
        let count = captures.names.len();
        let names: Vec<u8> = captures
            .names
            .iter()
            .flat_map(|name| name.unwrap_or("").bytes().chain([0]))
            .collect();
        let (function, registers) = matcher::Matcher::compile(pattern, flags, &name, captures)?;
        self.flow.regexps.functions.push(function);
        let source = mlir_str(source);
        let names = mlir_str(&names);
        let value = self.op(format!(
            "dyn.regexp.new @{name}, {source}, {}, {registers}, {count}, {names}",
            flags.bits()
        ));
        self.flow.new_object(self.value_flow(&value));
        Ok(value)
    }

    pub(super) fn regexp_callee(&self, callee: &Expression<'_>) -> bool {
        matches!(unwrap(callee), Expression::Identifier(id)
            if id.name.as_str() == "RegExp" && self.symbol(id).is_none())
    }

    pub(super) fn regexp_construct(
        &mut self,
        arguments: &[Argument<'_>],
        span: Span,
    ) -> Result<String> {
        let Some((source, pattern_text)) = self.regexp_argument(arguments.first()) else {
            return unsupported(span, "dynamic RegExp constructor pattern");
        };
        let Some((flags, flags_text)) = self.regexp_argument(arguments.get(1)) else {
            return unsupported(span, "dynamic RegExp constructor flags");
        };
        let mut mask = RegExpFlags::empty();
        for byte in flags {
            let flag = match byte {
                b'd' => RegExpFlags::D,
                b'g' => RegExpFlags::G,
                b'i' => RegExpFlags::I,
                b'm' => RegExpFlags::M,
                b's' => RegExpFlags::S,
                b'u' => RegExpFlags::U,
                b'v' => RegExpFlags::V,
                b'y' => RegExpFlags::Y,
                _ => return unsupported(span, "RegExp constructor with invalid flags"),
            };
            if mask.contains(flag) {
                return unsupported(span, "RegExp constructor with duplicate flags");
            }
            mask.insert(flag);
        }
        let allocator = Allocator::default();
        let Some(pattern) = ConstructorParser::new(
            &allocator,
            pattern_text,
            Some(flags_text),
            Options::default(),
        )
        .parse()
        .ok() else {
            return unsupported(span, "RegExp constructor with an invalid pattern or flags");
        };
        for arg in &arguments[2.min(arguments.len())..] {
            match arg {
                Argument::SpreadElement(_) => return unsupported(span, "RegExp spread arguments"),
                other => {
                    self.expr(other.to_expression())?;
                }
            }
        }
        self.emit_regexp(&pattern, source, mask)
    }

    fn regexp_argument<'a>(&self, arg: Option<&'a Argument<'a>>) -> Option<(&'a [u8], &'a str)>
    where
        Self: 'a,
    {
        let value = match arg {
            None => return Some((b"", "\"\"")),
            Some(Argument::SpreadElement(_)) => return None,
            Some(arg) => unwrap(arg.to_expression()),
        };
        let bytes = match value {
            Expression::StringLiteral(string) => string.value.as_bytes(),
            Expression::TemplateLiteral(template) if template.expressions.is_empty() => {
                template.quasis[0].value.cooked.as_ref()?.as_bytes()
            }
            _ => return None,
        };
        let span = value.span();
        let source = &self.m.source[span.start as usize..span.end as usize];
        Some((bytes, source))
    }
}
