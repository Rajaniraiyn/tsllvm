//! `process` global: `exit(code)` (more as the runtime grows).
//!
//! `exit` lowers to libc `exit()` declared `noreturn` — LLVM treats
//! everything after it as unreachable, which is exactly right.

use anyhow::{anyhow, Result};
use inkwell::values::FunctionValue;
use oxc_ast::ast::CallExpression;

use crate::codegen::{expect_num, argument_to_expression, Gen, Val};

use super::Global;

pub(crate) struct Process;

impl Process {
    fn exit_fn<'ctx>(gen: &mut Gen<'ctx>) -> FunctionValue<'ctx> {
        if let Some(f) = gen.module.get_function("exit") {
            return f;
        }
        let void = gen.context.void_type();
        let i32t = gen.context.i32_type();
        let fv = gen
            .module
            .add_function("exit", void.fn_type(&[i32t.into()], false), None);
        let kind = inkwell::attributes::Attribute::get_named_enum_kind_id("noreturn");
        let attr = gen.context.create_enum_attribute(kind, 0);
        fv.add_attribute(inkwell::attributes::AttributeLoc::Function, attr);
        fv
    }
}

impl Global for Process {
    fn object(&self) -> &'static str {
        "process"
    }

    fn supports(&self, method: &str) -> bool {
        matches!(method, "exit")
    }

    fn supported_list(&self) -> &'static str {
        "exit"
    }

    fn lower<'ctx>(
        &self,
        gen: &mut Gen<'ctx>,
        method: &str,
        call: &CallExpression<'_>,
    ) -> Result<Val<'ctx>> {
        match method {
            "exit" => {
                let code = if call.arguments.is_empty() {
                    gen.context.f64_type().const_float(0.0)
                } else {
                    let e = argument_to_expression(&call.arguments[0])?;
                    expect_num(gen.compile_expression(e)?, "process.exit")?
                };
                // Truncate toward zero (spec ToIntegerOrInfinity, sane range).
                let code_i = gen
                    .builder
                    .build_float_to_signed_int(code, gen.context.i32_type(), "exit.code")
                    .map_err(|e| anyhow!("exit: {e:?}"))?;
                let exit = Self::exit_fn(gen);
                gen.builder
                    .build_call(exit, &[code_i.into()], "exit")
                    .map_err(|e| anyhow!("exit: {e:?}"))?;
                gen.builder
                    .build_unreachable()
                    .map_err(|e| anyhow!("unreachable: {e:?}"))?;
                // Code after exit() is dead but must live in a fresh
                // block (an unreachable-terminated block can't continue).
                let parent = gen
                    .current_fn()
                    .map_err(|e| anyhow!("{e:?}"))?;
                let dead = gen.context.append_basic_block(parent, "exit.dead");
                gen.builder.position_at_end(dead);
                // Unreachable value (block never falls through).
                Ok(Val::Num(gen.const_f64(0.0)))
            }
            _ => unreachable!("guarded by supports()"),
        }
    }
}
