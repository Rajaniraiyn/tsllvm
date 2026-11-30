//! Ahead-of-time compilation of ECMAScript RegExp patterns.
use oxc_regular_expression::ast::Pattern;

use super::*;

mod compile;
mod matcher;
#[cfg(all(feature = "backend", target_os = "linux"))]
mod orc;
mod sets;

use compile::{CompiledMatcher, ConstructorError, compile_constructor, wtf8};

#[derive(Default)]
pub(super) struct Regexps {
    functions: Vec<String>,
}

impl Regexps {
    fn next_name(&self) -> String {
        format!("tsjs.regexp.{}", self.functions.len())
    }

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
        let name = self.flow.regexps.next_name();
        let flags = literal.regex.flags;
        let matcher = CompiledMatcher::from_pattern(pattern, flags, &name)?;
        Ok(self.emit_regexp(
            &name,
            matcher,
            literal.regex.pattern.text.as_str().as_bytes(),
            flags,
        ))
    }

    fn emit_regexp(
        &mut self,
        name: &str,
        matcher: CompiledMatcher,
        source: &[u8],
        flags: RegExpFlags,
    ) -> String {
        let CompiledMatcher {
            function,
            registers,
            captures,
            states,
            names,
        } = matcher;
        self.flow.regexps.functions.push(function);
        let source = mlir_str(source);
        let names = mlir_str(&names);
        let value = self.op(format!(
            "dyn.regexp.new @{name}, {source}, {}, {registers}, {captures}, {states}, {names}",
            flags.bits()
        ));
        self.flow.new_object(self.value_flow(&value));
        value
    }

    pub(super) fn regexp_construct(
        &mut self,
        intrinsic: usize,
        arguments: &[Argument<'_>],
        values: &[String],
        span: Span,
        construct: bool,
    ) -> Result<String> {
        // A compiled RegExp can supply its existing matcher to a clone.
        if let Some(argument) = arguments.first()
            && self.compiled_regexp_value(argument.to_expression(), 0)
            && self.regexp_argument(arguments.get(1)).as_deref() == Some(&[None])
        {
            if !construct {
                return Ok(self.native_intrinsic_call(intrinsic, values));
            }
            let callee = self.op(format!("dyn.intrinsic.value {intrinsic}"));
            let result = self.op(format!(
                "dyn.construct {callee}({}) \"RegExp\"",
                values.join(", ")
            ));
            self.flow.new_object(self.value_flow(&result));
            self.check_call(&result, None, &callee, values, span);
            self.flow
                .seed_builtin_exception(self.body_id, self.handlers.last().cloned());
            return Ok(result);
        }
        let (Some(patterns), Some(flags)) = (
            self.regexp_argument(arguments.first()),
            self.regexp_argument(arguments.get(1)),
        ) else {
            return Ok(self.regexp_dynamic(values, construct));
        };
        if patterns.len() * flags.len() > MAX_CONSTRUCTOR_VARIANTS {
            return Ok(self.regexp_dynamic(values, construct));
        }

        if patterns.len() == 1 && flags.len() == 1 {
            return self.regexp_static(&patterns[0], &flags[0], span);
        }

        let mut pairs = patterns
            .iter()
            .flat_map(|pattern| flags.iter().map(move |flags| (pattern, flags)))
            .peekable();
        let join = self.block();
        let mut results = Vec::new();
        while let Some((pattern, mask)) = pairs.next() {
            let fallback = if pairs.peek().is_some() {
                let pattern_match =
                    (patterns.len() > 1).then(|| self.regexp_argument_matches(pattern, &values[0]));
                let flag_match =
                    (flags.len() > 1).then(|| self.regexp_argument_matches(mask, &values[1]));
                let status = match (pattern_match, flag_match) {
                    (Some(a), Some(b)) => self.op(format!("arith.andi {a}, {b} : i1")),
                    (Some(status), None) | (None, Some(status)) => status,
                    (None, None) => unreachable!("multiple variants"),
                };
                let native = self.block();
                let other = self.block();
                self.term(format!("cf.cond_br {status}, {native}, {other}"));
                self.start(&native);
                Some(other)
            } else {
                None
            };
            let value = self.regexp_static(pattern, mask, span)?;
            self.term(format!("cf.br {join}({value} : !dyn.value)"));
            results.push(value);
            if let Some(fallback) = fallback {
                self.start(&fallback);
            }
        }
        let result = self.start_with_arg(&join);
        for value in results {
            self.flow
                .connect(self.value_flow(&value), self.value_flow(&result));
        }
        Ok(result)
    }

    fn regexp_dynamic(&mut self, values: &[String], construct: bool) -> String {
        let mut operands = values.iter().take(2).cloned().collect::<Vec<_>>();
        operands.resize_with(2, || self.undefined());
        let result = self.checked_object_op(format!(
            "dyn.regexp.dynamic {}, {}, {}",
            operands[0],
            operands[1],
            u64::from(construct)
        ));
        self.flow.new_object(self.value_flow(&result));
        result
    }

    fn compiled_regexp_value(&self, expression: &Expression<'_>, depth: usize) -> bool {
        if depth == 64 {
            return false;
        }
        match unwrap(expression) {
            Expression::RegExpLiteral(_) => true,
            Expression::Identifier(id) => self
                .symbol(id)
                .and_then(|symbol| self.m.constant_initializer(symbol))
                .is_some_and(|expression| self.compiled_regexp_value(expression, depth + 1)),
            _ => false,
        }
    }

    fn regexp_argument_matches(&mut self, value: &Option<Vec<u16>>, arg: &str) -> String {
        let expected = match value {
            Some(units) => self.string(&wtf8(units)),
            None => self.undefined(),
        };
        let equal = self.binary("seq", arg, &expected);
        self.truthy(&equal)
    }

    fn regexp_static(
        &mut self,
        source: &Option<Vec<u16>>,
        flags: &Option<Vec<u16>>,
        span: Span,
    ) -> Result<String> {
        let source = source.as_deref().unwrap_or_default();
        let flags = flags.as_deref().unwrap_or_default();
        let name = self.flow.regexps.next_name();
        match compile_constructor(source, flags, &name) {
            Ok((flags, matcher)) => Ok(self.emit_regexp(&name, matcher, &wtf8(source), flags)),
            Err(ConstructorError::Syntax(message)) => {
                self.throw_error_wtf8("SyntaxError", &wtf8(&message));
                Ok(self.undefined())
            }
            Err(ConstructorError::Unsupported(error)) => Err(CompileError { span, ..error }),
        }
    }

    fn regexp_argument(&self, argument: Option<&Argument<'_>>) -> Option<Vec<Option<Vec<u16>>>> {
        let mut values = match argument {
            None => return Some(vec![None]),
            Some(Argument::SpreadElement(_)) => return None,
            Some(arg) => self.regexp_alternatives(arg.to_expression(), 0)?,
        };
        values.sort_unstable();
        values.dedup();
        Some(values)
    }

    fn regexp_alternatives(
        &self,
        expr: &Expression<'_>,
        depth: usize,
    ) -> Option<Vec<Option<Vec<u16>>>> {
        if depth == 64 {
            return None;
        }
        if let Expression::ConditionalExpression(conditional) = unwrap(expr) {
            let mut result = self.regexp_alternatives(&conditional.consequent, depth + 1)?;
            result.extend(self.regexp_alternatives(&conditional.alternate, depth + 1)?);
            return (result.len() <= MAX_CONSTRUCTOR_VARIANTS).then_some(result);
        }
        if let Expression::Identifier(id) = unwrap(expr)
            && let Some(symbol) = self.symbol(id)
        {
            let initializer = self.m.constant_initializer(symbol)?;
            return self.regexp_alternatives(initializer, depth + 1);
        }
        self.static_string(expr, depth).map(|value| vec![value])
    }
}

const MAX_CONSTRUCTOR_VARIANTS: usize = 16;
