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
        let (function, registers, states) =
            matcher::Matcher::compile(pattern, flags, &name, captures)?;
        self.flow.regexps.functions.push(function);
        let source = mlir_str(source);
        let names = mlir_str(&names);
        let value = self.op(format!(
            "dyn.regexp.new @{name}, {source}, {}, {registers}, {count}, {states}, {names}",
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
        let Some(source) = self.regexp_argument(arguments.first()) else {
            return unsupported(span, "dynamic RegExp constructor pattern");
        };
        let Some(flags) = self.regexp_argument(arguments.get(1)) else {
            return unsupported(span, "dynamic RegExp constructor flags");
        };
        // Keep evaluation and TDZ checks for arguments with a statically known
        // value. Additional arguments can also change state or throw.
        for arg in arguments {
            match arg {
                Argument::SpreadElement(_) => return unsupported(span, "RegExp spread arguments"),
                other => {
                    self.expr(other.to_expression())?;
                }
            }
        }
        let Some(mask) = parse_flags(&flags) else {
            let Ok(flags) = String::from_utf16(&flags) else {
                return unsupported(
                    span,
                    "invalid RegExp constructor flags with lone surrogates",
                );
            };
            self.throw_error(
                "SyntaxError",
                &format!("Invalid flags supplied to RegExp constructor '{flags}'"),
            );
            return Ok(self.undefined());
        };

        let pattern_text = quote_units(&source);
        let flags_text = quote_units(&flags);
        let allocator = Allocator::default();
        let pattern = match ConstructorParser::new(
            &allocator,
            &pattern_text,
            Some(&flags_text),
            Options::default(),
        )
        .parse()
        {
            Ok(pattern) => pattern,
            Err(error) => {
                let (Ok(source), Ok(flags)) =
                    (String::from_utf16(&source), String::from_utf16(&flags))
                else {
                    return unsupported(
                        span,
                        "invalid RegExp constructor pattern with lone surrogates",
                    );
                };
                let Some(reason) = syntax_error_reason(&error.to_string(), &source) else {
                    return unsupported(span, "RegExp constructor pattern syntax error");
                };
                self.throw_error(
                    "SyntaxError",
                    &format!("Invalid regular expression: /{source}/{flags}: {reason}"),
                );
                return Ok(self.undefined());
            }
        };
        self.emit_regexp(&pattern, &wtf8(&source), mask)
            .map_err(|error| CompileError { span, ..error })
    }

    fn regexp_argument(&self, argument: Option<&Argument<'_>>) -> Option<Vec<u16>> {
        match argument {
            None => Some(Vec::new()),
            Some(Argument::SpreadElement(_)) => None,
            Some(arg) => self
                .regexp_string(arg.to_expression(), 0)
                .map(Option::unwrap_or_default),
        }
    }

    fn regexp_string(&self, expression: &Expression<'_>, depth: usize) -> Option<Option<Vec<u16>>> {
        // This also bounds work for circular constant references.
        if depth == 64 {
            return None;
        }
        match unwrap(expression) {
            Expression::StringLiteral(string) => Some(Some(string.value.encode_utf16().collect())),
            Expression::TemplateLiteral(template) => {
                let mut result = Vec::new();
                for (i, quasi) in template.quasis.iter().enumerate() {
                    result.extend(quasi.value.cooked.as_ref()?.encode_utf16());
                    if let Some(expr) = template.expressions.get(i) {
                        if let Some(text) = self.regexp_string(expr, depth + 1)? {
                            result.extend(text);
                        } else {
                            result.extend("undefined".encode_utf16());
                        }
                    }
                }
                Some(Some(result))
            }
            Expression::Identifier(id) => {
                let Some(binding) = self.symbol(id) else {
                    return (id.name == "undefined").then_some(None);
                };
                let initializer = self.m.regexp_constants.get(&binding)?;
                self.regexp_string(initializer, depth + 1)
            }
            Expression::UnaryExpression(unary) if unary.operator == UnaryOperator::Void => {
                Some(None)
            }
            Expression::BinaryExpression(binary) if binary.operator == BinaryOperator::Addition => {
                let lhs = self.regexp_string(&binary.left, depth + 1)?;
                let rhs = self.regexp_string(&binary.right, depth + 1)?;
                match (lhs, rhs) {
                    (Some(mut lhs), Some(rhs)) => {
                        lhs.extend(rhs);
                        Some(Some(lhs))
                    }
                    (None, Some(rhs)) => {
                        Some(Some("undefined".encode_utf16().chain(rhs).collect()))
                    }
                    (Some(mut lhs), None) => {
                        lhs.extend("undefined".encode_utf16());
                        Some(Some(lhs))
                    }
                    (None, None) => None,
                }
            }
            _ => None,
        }
    }
}

fn parse_flags(flags: &[u16]) -> Option<RegExpFlags> {
    let mut mask = RegExpFlags::empty();
    for &unit in flags {
        let flag = match u8::try_from(unit).ok()? {
            b'd' => RegExpFlags::D,
            b'g' => RegExpFlags::G,
            b'i' => RegExpFlags::I,
            b'm' => RegExpFlags::M,
            b's' => RegExpFlags::S,
            b'u' => RegExpFlags::U,
            b'v' => RegExpFlags::V,
            b'y' => RegExpFlags::Y,
            _ => return None,
        };
        if mask.contains(flag) {
            return None;
        }
        mask.insert(flag);
    }
    (!mask.contains(RegExpFlags::U | RegExpFlags::V)).then_some(mask)
}

fn quote_units(units: &[u16]) -> String {
    let mut source = String::from("\"");
    for unit in units {
        let _ = write!(source, "\\u{unit:04x}");
    }
    source.push('"');
    source
}

fn wtf8(units: &[u16]) -> Vec<u8> {
    let mut result = Vec::new();
    for cp in char::decode_utf16(units.iter().copied()) {
        match cp {
            Ok(cp) => result.extend_from_slice(cp.encode_utf8(&mut [0; 4]).as_bytes()),
            Err(error) => {
                let unit = error.unpaired_surrogate();
                result.extend([
                    0xed,
                    0x80 | ((unit >> 6) as u8 & 0x3f),
                    0x80 | (unit as u8 & 0x3f),
                ]);
            }
        }
    }
    result
}

fn syntax_error_reason(diagnostic: &str, source: &str) -> Option<&'static str> {
    let reason = diagnostic.strip_prefix("Invalid regular expression: ")?;
    Some(match reason {
        "Unterminated group" | "Unterminated capturing group" => "Unterminated group",
        "Unterminated character class" => "Unterminated character class",
        "Unterminated capturing group name" | "Group specifier is empty" => {
            "Invalid capture group name"
        }
        "Duplicated capturing group names" => "Duplicate capture group name",
        "Character class range out of order" => "Range out of order in character class",
        "Numbers out of order in braced quantifier" => "numbers out of order in {} quantifier",
        "Invalid unicode escape sequence" => "Invalid Unicode escape",
        "Invalid escape sequence" if source.ends_with('\\') => "\\ at end of pattern",
        "Invalid escape sequence" => "Invalid escape",
        "Invalid braced quantifier" => "Incomplete quantifier",
        reason if reason.starts_with("Lone quantifier found") => "Nothing to repeat",
        _ => return None,
    })
}
