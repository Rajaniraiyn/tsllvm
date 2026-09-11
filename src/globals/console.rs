//! `console` global: `log / warn / error / info / debug` (+ bare `print`).
//!
//! Lowered to native `printf` calls emitted inline (Perry lesson: inline
//! IR optimizes; opaque runtime calls don't). Numbers/booleans print via
//! `%g`; string literals via `%s` with no `f64` round-trip.

use anyhow::Result;
use inkwell::values::FunctionValue;
use oxc_ast::ast::{CallExpression, Expression, TemplateLiteral};

use crate::codegen::{Val, argument_to_expression, Gen};

use super::Global;

pub(crate) struct Console;

impl Console {
    /// `console.assert(cond, ...args)` — prints `Assertion failed` + args
    /// iff `cond` is falsy (spec: no throw, just reporting).
    fn lower_assert<'ctx>(
        gen: &mut Gen<'ctx>,
        call: &CallExpression<'_>,
    ) -> Result<Val<'ctx>> {
        use crate::codegen::expect_num;
        let mut args = call.arguments.iter();
        let Some(first) = args.next() else {
            anyhow::bail!("console.assert needs a condition");
        };
        let cond_e = argument_to_expression(first)?;
        let cond = expect_num(gen.compile_expression(cond_e)?, "assert")?;
        let zero = gen.const_f64(0.0);
        let ok = gen
            .builder
            .build_float_compare(
                inkwell::FloatPredicate::ONE,
                cond,
                zero,
                "assert.ok",
            )
            .map_err(|e| anyhow::anyhow!("assert: {e:?}"))?;
        let parent = gen
            .current_fn()
            .map_err(|e| anyhow::anyhow!("{e:?}"))?;
        let print_bb = gen.context.append_basic_block(parent, "assert.print");
        let done_bb = gen.context.append_basic_block(parent, "assert.done");
        gen.builder
            .build_conditional_branch(ok, done_bb, print_bb)
            .map_err(|e| anyhow::anyhow!("assert br: {e:?}"))?;
        gen.builder.position_at_end(print_bb);
        let printf = gen.printf_fn();
        let rest: Vec<_> = args.collect();
        if rest.is_empty() {
            let fmt = gen
                .builder
                .build_global_string_ptr("Assertion failed\n", "fmt.assert")
                .map_err(|e| anyhow::anyhow!("fmt: {e:?}"))?;
            gen.builder
                .build_call(printf, &[fmt.as_pointer_value().into()], "assert")
                .map_err(|e| anyhow::anyhow!("printf: {e:?}"))?;
        } else {
            let head = gen
                .builder
                .build_global_string_ptr("Assertion failed: ", "fmt.assert")
                .map_err(|e| anyhow::anyhow!("fmt: {e:?}"))?;
            gen.builder
                .build_call(
                    printf,
                    &[head.as_pointer_value().into()],
                    "assert.head",
                )
                .map_err(|e| anyhow::anyhow!("printf: {e:?}"))?;
            for (i, a) in rest.iter().enumerate() {
                let e = argument_to_expression(a)?;
                let last = i + 1 == rest.len();
                print_arg(gen, printf, "", e, if last { "\n" } else { " " })?;
            }
        }
        gen.builder
            .build_unconditional_branch(done_bb)
            .map_err(|e| anyhow::anyhow!("assert done: {e:?}"))?;
        gen.builder.position_at_end(done_bb);
        Ok(Val::Num(gen.const_f64(0.0)))
    }
}

impl Global for Console {
    fn object(&self) -> &'static str {
        "console"
    }

    fn supports(&self, method: &str) -> bool {
        matches!(
            method,
            "log" | "info" | "warn" | "error" | "debug" | "assert"
        )
    }

    fn supported_list(&self) -> &'static str {
        "log/warn/error/info/debug/assert"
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
            "assert" => return Self::lower_assert(gen, call),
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
            print_arg(gen, printf, prefix, e, suffix)?;
        }
        Ok(Val::Num(gen.const_f64(0.0)))
    }
}

/// Print one call argument (strings/bools/templates/typeof/values).
fn print_arg<'ctx>(
    gen: &mut Gen<'ctx>,
    printf: FunctionValue<'ctx>,
    prefix: &str,
    e: &Expression<'_>,
    suffix: &str,
) -> Result<()> {
    // Template literals fold at compile time (pieces are static).
    if let Expression::TemplateLiteral(t) = e {
        return print_template(gen, printf, prefix, t, suffix);
    }
    // `typeof x` prints the static word (operand still evaluates).
    if let Expression::UnaryExpression(ue) = e {
        if ue.operator == oxc_syntax::operator::UnaryOperator::Typeof {
            let word = match &ue.argument {
                Expression::BooleanLiteral(_) => "boolean",
                Expression::NullLiteral(_) => "object",
                Expression::StringLiteral(_) | Expression::TemplateLiteral(_) => "string",
                Expression::ArrayExpression(_)
                | Expression::ObjectExpression(_)
                | Expression::ComputedMemberExpression(_)
                | Expression::StaticMemberExpression(_) => "object",
                Expression::Identifier(id)
                    if gen.functions.contains_key(id.name.as_str()) =>
                {
                    "function"
                }
                // Undeclared names are "undefined" (typeof never throws).
                Expression::Identifier(id)
                    if !gen.vars.contains_key(id.name.as_str()) =>
                {
                    "undefined"
                }
                _ => {
                    // Evaluate (side effects preserved), classify the value.
                    match gen.compile_expression(&ue.argument)? {
                        Val::Num(_) => "number",
                        Val::Arr(_) | Val::Obj { .. } => "object",
                        Val::Str(_) => "string",
                        Val::Func(_) => "function",
                    }
                }
            };
            print_str(gen, printf, prefix, word, suffix)?;
            return Ok(());
        }
    }
    // String literals go through %s directly (no f64 round-trip).
    if let Expression::StringLiteral(s) = e {
        print_str(gen, printf, prefix, s.value.as_str(), suffix)?;
        return Ok(());
    }
    // `import.meta.url` / `filename` / `dirname`: compile-time constants.
    if let Expression::StaticMemberExpression(sm) = e {
        if matches!(&sm.object, Expression::ImportMeta(_)) {
            let prop = sm.property.name.as_str();
            let path = gen.module_paths[gen.module_idx].clone();
            let text = match prop {
                "url" => format!("file://{path}"),
                "filename" => path,
                "dirname" => std::path::Path::new(&path)
                    .parent()
                    .map_or_else(|| ".".to_string(), |p| p.display().to_string()),
                _ => {
                    anyhow::bail!("import.meta only exposes .main/.url/.filename/.dirname in V0")
                }
            };
            print_str(gen, printf, prefix, &text, suffix)?;
            return Ok(());
        }
    }
    // Booleans print as true/false (spec), not 1/0.
    if let Expression::BooleanLiteral(b) = e {
        print_str(
            gen,
            printf,
            prefix,
            if b.value { "true" } else { "false" },
            suffix,
        )?;
        return Ok(());
    }
    let v = gen.with_stack_hint(true, |g| g.compile_expression(e))?;
    print_val(gen, printf, prefix, v, suffix)
}

/// Print a raw string piece.
fn print_str<'ctx>(
    gen: &mut Gen<'ctx>,
    printf: FunctionValue<'ctx>,
    prefix: &str,
    text: &str,
    suffix: &str,
) -> Result<()> {
    let fmt = gen
        .builder
        .build_global_string_ptr(format!("{prefix}%s{suffix}").as_str(), "fmt.str")
        .map_err(|e| anyhow::anyhow!("fmt: {e:?}"))?;
    let val = gen
        .builder
        .build_global_string_ptr(text, "str.arg")
        .map_err(|e| anyhow::anyhow!("str: {e:?}"))?;
    gen.builder
        .build_call(
            printf,
            &[fmt.as_pointer_value().into(), val.as_pointer_value().into()],
            "log.str",
        )
        .map_err(|e| anyhow::anyhow!("printf: {e:?}"))?;
    Ok(())
}

/// Print a template literal: static quasis + interpolated values.
fn print_template<'ctx>(
    gen: &mut Gen<'ctx>,
    printf: FunctionValue<'ctx>,
    prefix: &str,
    t: &TemplateLiteral<'_>,
    suffix: &str,
) -> Result<()> {
    let mut first = true;
    let mut quasi_it = t.quasis.iter();
    // Leading quasi carries the method prefix.
    if let Some(q) = quasi_it.next() {
        let cooked = q.value.cooked.as_ref().ok_or_else(|| {
            anyhow::anyhow!("invalid escape in template literal")
        })?;
        let head = if first {
            first = false;
            format!("{prefix}{}", cooked.as_str())
        } else {
            cooked.as_str().to_string()
        };
        print_raw(gen, printf, &head)?;
    }
    for (e, q) in t.expressions.iter().zip(quasi_it) {
        // Interpolations print without prefix/suffix of their own.
        match e {
            Expression::StringLiteral(s) => print_raw(gen, printf, s.value.as_str())?,
            Expression::BooleanLiteral(b) => {
                print_raw(gen, printf, if b.value { "true" } else { "false" })?;
            }
            _ => {
                let v = gen.with_stack_hint(true, |g| g.compile_expression(e))?;
                print_val(gen, printf, "", v, "")?;
            }
        }
        let cooked = q.value.cooked.as_ref().ok_or_else(|| {
            anyhow::anyhow!("invalid escape in template literal")
        })?;
        print_raw(gen, printf, cooked.as_str())?;
    }
    print_raw(gen, printf, suffix)?;
    let _ = first;
    Ok(())
}

/// Print a raw piece with no formatting.
fn print_raw<'ctx>(
    gen: &mut Gen<'ctx>,
    printf: FunctionValue<'ctx>,
    text: &str,
) -> Result<()> {
    let fmt = gen
        .builder
        .build_global_string_ptr("%s", "fmt.raw")
        .map_err(|e| anyhow::anyhow!("fmt: {e:?}"))?;
    let val = gen
        .builder
        .build_global_string_ptr(text, "raw.arg")
        .map_err(|e| anyhow::anyhow!("str: {e:?}"))?;
    gen.builder
        .build_call(
            printf,
            &[fmt.as_pointer_value().into(), val.as_pointer_value().into()],
            "log.raw",
        )
        .map_err(|e| anyhow::anyhow!("printf: {e:?}"))?;
    Ok(())
}

/// Print a lowered value with prefix/suffix.
fn print_val<'ctx>(
    gen: &mut Gen<'ctx>,
    printf: FunctionValue<'ctx>,
    prefix: &str,
    v: Val<'ctx>,
    suffix: &str,
) -> Result<()> {
    match v {
        Val::Str(base) => {
            return crate::codegen::strvals::print_str_value(
                gen,
                prefix,
                base,
                suffix == "\n",
            );
        }
                Val::Arr(arr) => {
                    crate::codegen::array::print_array(gen, prefix, arr, suffix == "\n")?;
                }
                Val::Obj { ptr, shape } => {
                    let class = gen.shapes[shape as usize].class.clone();
                    match class.as_deref() {
                        Some("Set") => {
                            crate::codegen::collections::print_coll(
                                gen, prefix, ptr, shape, suffix == "\n", true,
                            )?;
                        }
                        Some("Map") => {
                            crate::codegen::collections::print_coll(
                                gen, prefix, ptr, shape, suffix == "\n", false,
                            )?;
                        }
                        Some("Promise") => {
                            crate::codegen::promise::print_promise(
                                gen,
                                prefix,
                                ptr,
                                suffix == "\n",
                            )?;
                        }
                        Some(c) if c.starts_with("Generator$") => {
                            let fmt = gen
                                .builder
                                .build_global_string_ptr(
                                    format!("{prefix}Generator {{}}{suffix}").as_str(),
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
                            gen, prefix, ptr, shape, suffix == "\n",
                        )?,
                    }
                }
                Val::Func(_) => {
                    let fmt = gen
                        .builder
                        .build_global_string_ptr(
                            format!("{prefix}[Function]{suffix}").as_str(),
                            "fmt.func",
                        )
                        .map_err(|e| anyhow::anyhow!("fmt: {e:?}"))?;
                    gen.builder
                        .build_call(
                            printf,
                            &[fmt.as_pointer_value().into()],
                            "log.func",
                        )
                        .map_err(|e| anyhow::anyhow!("printf: {e:?}"))?;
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
            Ok(())
}
