//! `console` global: `log / warn / error / info / debug` (+ bare `print`).
//!
//! Lowered to native `printf` calls emitted inline (Perry lesson: inline
//! IR optimizes; opaque runtime calls don't). Numbers/booleans print via
//! `%g`; string literals via `%s` with no `f64` round-trip.

use anyhow::Result;
use inkwell::values::FloatValue;
use oxc_ast::ast::{CallExpression, Expression};

use crate::codegen::{argument_to_expression, Gen};

use super::Global;

pub(crate) struct Console;

impl Global for Console {
    fn object(&self) -> &'static str {
        "console"
    }

    fn supports(&self, method: &str) -> bool {
        matches!(method, "log" | "info" | "warn" | "error" | "debug")
    }

    fn supported_list(&self) -> &'static str {
        "log/warn/error/info/debug"
    }

    fn lower<'ctx>(
        &self,
        gen: &mut Gen<'ctx>,
        method: &str,
        call: &CallExpression<'_>,
    ) -> Result<FloatValue<'ctx>> {
        let prefix = match method {
            "log" => "",
            "info" => "[info] ",
            "warn" => "[warn] ",
            "error" => "[error] ",
            "debug" => "[debug] ",
            _ => unreachable!("guarded by supports()"),
        };
        let printf = gen.printf_fn();
        if call.arguments.is_empty() {
            let fmt = gen
                .builder
                .build_global_string_ptr(format!("{prefix}\n").as_str(), "fmt.nl")
                .map_err(|e| anyhow::anyhow!("fmt: {e:?}"))?;
            gen.builder
                .build_call(printf, &[fmt.as_pointer_value().into()], "log")
                .map_err(|e| anyhow::anyhow!("printf: {e:?}"))?;
            return Ok(gen.const_f64(0.0));
        }
        for (i, a) in call.arguments.iter().enumerate() {
            let e = argument_to_expression(a)?;
            let last = i + 1 == call.arguments.len();
            let suffix = if last { "\n" } else { " " };
            // String literals go through %s directly (no f64 round-trip).
            if let Expression::StringLiteral(s) = e {
                let fmt = gen
                    .builder
                    .build_global_string_ptr(
                        format!("{prefix}%s{suffix}").as_str(),
                        "fmt.str",
                    )
                    .map_err(|e| anyhow::anyhow!("fmt: {e:?}"))?;
                let val = gen
                    .builder
                    .build_global_string_ptr(s.value.as_str(), "str.arg")
                    .map_err(|e| anyhow::anyhow!("str: {e:?}"))?;
                gen.builder
                    .build_call(
                        printf,
                        &[fmt.as_pointer_value().into(), val.as_pointer_value().into()],
                        "log.str",
                    )
                    .map_err(|e| anyhow::anyhow!("printf: {e:?}"))?;
                continue;
            }
            let v = gen.compile_expression(e)?;
            let fmt = gen
                .builder
                .build_global_string_ptr(format!("{prefix}%g{suffix}").as_str(), "fmt.num")
                .map_err(|e| anyhow::anyhow!("fmt: {e:?}"))?;
            gen.builder
                .build_call(
                    printf,
                    &[fmt.as_pointer_value().into(), v.into()],
                    "log.num",
                )
                .map_err(|e| anyhow::anyhow!("printf: {e:?}"))?;
        }
        Ok(gen.const_f64(0.0))
    }
}
