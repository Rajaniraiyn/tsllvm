//! `console` global: `log / warn / error / info / debug` (+ bare `print`).
//!
//! Lowered to native `printf` calls emitted inline (Perry lesson: inline
//! IR optimizes; opaque runtime calls don't). Numbers/booleans print via
//! `%g`; string literals via `%s` with no `f64` round-trip.

use anyhow::Result;
use oxc_ast::ast::{CallExpression, Expression};

use crate::codegen::{Val, argument_to_expression, Gen};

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
    ) -> Result<Val<'ctx>> {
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
            return Ok(Val::Num(gen.const_f64(0.0)));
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
            // `import.meta.url` / `filename` / `dirname`: compile-time
            // path constants — printable directly (no string values yet).
            if let Expression::StaticMemberExpression(sm) = e {
                if matches!(&sm.object, Expression::ImportMeta(_)) {
                    let prop = sm.property.name.as_str();
                    let path = gen.module_paths[gen.module_idx].clone();
                    let text = match prop {
                        "url" => format!("file://{path}"),
                        "filename" => path,
                        "dirname" => std::path::Path::new(&path)
                            .parent()
                            .map_or_else(
                                || ".".to_string(),
                                |p| p.display().to_string(),
                            ),
                        _ => {
                            anyhow::bail!("import.meta only exposes .main/.url/.filename/.dirname in V0")
                        }
                    };
                    let fmt = gen
                        .builder
                        .build_global_string_ptr(
                            format!("{prefix}%s{suffix}").as_str(),
                            "fmt.meta",
                        )
                        .map_err(|e| anyhow::anyhow!("fmt: {e:?}"))?;
                    let val = gen
                        .builder
                        .build_global_string_ptr(text.as_str(), "meta.arg")
                        .map_err(|e| anyhow::anyhow!("str: {e:?}"))?;
                    gen.builder
                        .build_call(
                            printf,
                            &[fmt.as_pointer_value().into(), val.as_pointer_value().into()],
                            "log.meta",
                        )
                        .map_err(|e| anyhow::anyhow!("printf: {e:?}"))?;
                    continue;
                }
            }
            // Booleans print as true/false (spec), not 1/0.
            if let Expression::BooleanLiteral(b) = e {
                let word = if b.value { "true" } else { "false" };
                let fmt = gen
                    .builder
                    .build_global_string_ptr(
                        format!("{prefix}%s{suffix}").as_str(),
                        "fmt.bool",
                    )
                    .map_err(|e| anyhow::anyhow!("fmt: {e:?}"))?;
                let val = gen
                    .builder
                    .build_global_string_ptr(word, "bool.arg")
                    .map_err(|e| anyhow::anyhow!("str: {e:?}"))?;
                gen.builder
                    .build_call(
                        printf,
                        &[fmt.as_pointer_value().into(), val.as_pointer_value().into()],
                        "log.bool",
                    )
                    .map_err(|e| anyhow::anyhow!("printf: {e:?}"))?;
                continue;
            }
            let v = gen.with_stack_hint(true, |g| g.compile_expression(e))?;
            match v {
                Val::Arr(arr) => {
                    crate::codegen::array::print_array(gen, prefix, arr, last)?;
                }
                Val::Obj { ptr, shape } => {
                    let class = gen.shapes[shape as usize].class.clone();
                    match class.as_deref() {
                        Some("Set") => {
                            crate::codegen::collections::print_coll(
                                gen, prefix, ptr, shape, last, true,
                            )?;
                        }
                        Some("Map") => {
                            crate::codegen::collections::print_coll(
                                gen, prefix, ptr, shape, last, false,
                            )?;
                        }
                        Some(c) if c.starts_with("Generator$") => {
                            let fmt = gen
                                .builder
                                .build_global_string_ptr(
                                    format!("{prefix}Generator {{}}{}", if last { "\n" } else { " " }).as_str(),
                                    "fmt.gen",
                                )
                                .map_err(|e| anyhow::anyhow!("fmt: {e:?}"))?;
                            gen.builder
                                .build_call(
                                    printf,
                                    &[fmt.as_pointer_value().into()],
                                    "log.gen",
                                )
                                .map_err(|e| anyhow::anyhow!("printf: {e:?}"))?;
                        }
                        _ => crate::codegen::object::print_obj(
                            gen, prefix, ptr, shape, last,
                        )?,
                    }
                }
                Val::Num(f) => {
                    let fmt = gen
                        .builder
                        .build_global_string_ptr(
                            format!("{prefix}%g{suffix}").as_str(),
                            "fmt.num",
                        )
                        .map_err(|e| anyhow::anyhow!("fmt: {e:?}"))?;
                    gen.builder
                        .build_call(
                            printf,
                            &[fmt.as_pointer_value().into(), f.into()],
                            "log.num",
                        )
                        .map_err(|e| anyhow::anyhow!("printf: {e:?}"))?;
                }
            }
        }
        Ok(Val::Num(gen.const_f64(0.0)))
    }
}
