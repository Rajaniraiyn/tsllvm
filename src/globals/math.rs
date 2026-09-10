//! `Math` global: pure numeric functions + constants.
//!
//! Single-arg functions lower to LLVM intrinsics (`llvm.sqrt.f64`,
//! `llvm.floor.f64`, …) so the middle-end sees through them instead of
//! opaque `libm` calls. `min`/`max` fold `llvm.minnum/maxnum` pairwise
//! (`Math.min()` is `+∞`, `Math.max()` is `-∞` per spec).
//!
//! V0 divergences (documented, not silent): `round` uses
//! `floor(x + 0.5)` (matches except the `±0.5` sign edge);
//! `random` needs a runtime entropy source (clear error).

use anyhow::{anyhow, Result};
use inkwell::values::{BasicValueEnum, FloatValue, FunctionValue};
use oxc_ast::ast::CallExpression;

use crate::codegen::{Val, argument_to_expression, expect_num, Gen};

use super::Global;

pub(crate) struct Math;

impl Math {
    fn intrinsic<'ctx>(
        gen: &mut Gen<'ctx>,
        name: &str,
        arg: FloatValue<'ctx>,
    ) -> Result<FloatValue<'ctx>> {
        let fv = Self::declare(gen, name)?;
        let call = gen
            .builder
            .build_call(fv, &[arg.into()], name)
            .map_err(|e| anyhow!("{name}: {e:?}"))?;
        match call.try_as_basic_value().basic() {
            Some(BasicValueEnum::FloatValue(f)) => Ok(f),
            other => anyhow::bail!("{name} did not return f64: {other:?}"),
        }
    }

    fn declare<'ctx>(gen: &mut Gen<'ctx>, name: &str) -> Result<FunctionValue<'ctx>> {
        if let Some(f) = gen.module.get_function(name) {
            return Ok(f);
        }
        let f64t = gen.context.f64_type();
        Ok(gen
            .module
            .add_function(name, f64t.fn_type(&[f64t.into()], false), None))
    }

    fn one_arg<'ctx>(
        gen: &mut Gen<'ctx>,
        method: &str,
        call: &CallExpression<'_>,
    ) -> Result<FloatValue<'ctx>> {
        if call.arguments.len() != 1 {
            anyhow::bail!("Math.{method} expects 1 argument, got {}", call.arguments.len());
        }
        let e = argument_to_expression(&call.arguments[0])?;
        let v = expect_num(gen.compile_expression(e)?, &format!("Math.{method}"))?;
        Ok(v)
    }
}

impl Global for Math {
    fn object(&self) -> &'static str {
        "Math"
    }

    fn supports(&self, method: &str) -> bool {
        matches!(
            method,
            "abs" | "sqrt" | "floor" | "ceil" | "trunc" | "round" | "exp"
                | "log" | "sin" | "cos" | "tan" | "pow" | "min" | "max"
                | "hypot"
        )
    }

    fn supported_list(&self) -> &'static str {
        "abs/sqrt/floor/ceil/trunc/round/exp/log/sin/cos/tan/pow/min/max/hypot"
    }

    fn lower<'ctx>(
        &self,
        gen: &mut Gen<'ctx>,
        method: &str,
        call: &CallExpression<'_>,
    ) -> Result<Val<'ctx>> {
        let v = match method {
            "abs" => { let a = Self::one_arg(gen, method, call)?; Self::intrinsic(gen, "llvm.fabs.f64", a)? },
            "sqrt" => { let a = Self::one_arg(gen, method, call)?; Self::intrinsic(gen, "llvm.sqrt.f64", a)? },
            "floor" => { let a = Self::one_arg(gen, method, call)?; Self::intrinsic(gen, "llvm.floor.f64", a)? },
            "ceil" => { let a = Self::one_arg(gen, method, call)?; Self::intrinsic(gen, "llvm.ceil.f64", a)? },
            "trunc" => { let a = Self::one_arg(gen, method, call)?; Self::intrinsic(gen, "llvm.trunc.f64", a)? },
            "exp" => { let a = Self::one_arg(gen, method, call)?; Self::intrinsic(gen, "llvm.exp.f64", a)? },
            "log" => { let a = Self::one_arg(gen, method, call)?; Self::intrinsic(gen, "llvm.log.f64", a)? },
            "sin" => { let a = Self::one_arg(gen, method, call)?; Self::intrinsic(gen, "llvm.sin.f64", a)? },
            "cos" => { let a = Self::one_arg(gen, method, call)?; Self::intrinsic(gen, "llvm.cos.f64", a)? },
            "tan" => { let a = Self::one_arg(gen, method, call)?; Self::intrinsic(gen, "llvm.tan.f64", a)? },
            "round" => {
                // floor(x + 0.5); V0 divergence: ±0.5 sign edge.
                let x = Self::one_arg(gen, method, call)?;
                let half = gen.context.f64_type().const_float(0.5);
                let shifted = gen
                    .builder
                    .build_float_add(x, half, "round.shift")
                    .map_err(|e| anyhow!("round: {e:?}"))?;
                Self::intrinsic(gen, "llvm.floor.f64", shifted)?
            }
            "pow" => {
                if call.arguments.len() != 2 {
                    anyhow::bail!("Math.pow expects 2 arguments");
                }
                let base = expect_num(
                    gen.compile_expression(argument_to_expression(&call.arguments[0])?)?,
                    "Math.pow base",
                )?;
                let exp = expect_num(
                    gen.compile_expression(argument_to_expression(&call.arguments[1])?)?,
                    "Math.pow exp",
                )?;
                let pow = gen.get_or_declare_pow()?;
                let c = gen
                    .builder
                    .build_call(pow, &[base.into(), exp.into()], "pow")
                    .map_err(|e| anyhow!("pow: {e:?}"))?;
                match c.try_as_basic_value().basic() {
                    Some(BasicValueEnum::FloatValue(f)) => f,
                    other => anyhow::bail!("pow did not return f64: {other:?}"),
                }
            }
            "min" | "max" => {
                let intr = if method == "min" {
                    "llvm.minnum.f64"
                } else {
                    "llvm.maxnum.f64"
                };
                // Math.min() is +∞, Math.max() is -∞.
                let mut acc = if method == "min" {
                    gen.context.f64_type().const_float(f64::INFINITY)
                } else {
                    gen.context.f64_type().const_float(f64::NEG_INFINITY)
                };
                for a in call.arguments.iter() {
                    let v = expect_num(
                        gen.compile_expression(argument_to_expression(a)?)?,
                        &format!("Math.{method}"),
                    )?;
                    let f = Self::declare(gen, intr)?;
                    let c = gen
                        .builder
                        .build_call(f, &[acc.into(), v.into()], method)
                        .map_err(|e| anyhow!("{method}: {e:?}"))?;
                    acc = match c.try_as_basic_value().basic() {
                        Some(BasicValueEnum::FloatValue(f)) => f,
                        other => anyhow::bail!("{method} did not return f64: {other:?}"),
                    };
                }
                acc
            }
            "hypot" => {
                // sqrt(sum of squares) via plain arithmetic (no libm call).
                let mut acc = gen.context.f64_type().const_float(0.0);
                for a in call.arguments.iter() {
                    let v = expect_num(
                        gen.compile_expression(argument_to_expression(a)?)?,
                        "Math.hypot",
                    )?;
                    let sq = gen
                        .builder
                        .build_float_mul(v, v, "hypot.sq")
                        .map_err(|e| anyhow!("hypot: {e:?}"))?;
                    acc = gen
                        .builder
                        .build_float_add(acc, sq, "hypot.acc")
                        .map_err(|e| anyhow!("hypot: {e:?}"))?;
                }
                Self::intrinsic(gen, "llvm.sqrt.f64", acc)?
            }
            _ => unreachable!("guarded by supports()"),
        };
        Ok(Val::Num(v))
    }

    fn member<'ctx>(&self, gen: &mut Gen<'ctx>, property: &str) -> Result<Option<Val<'ctx>>> {
        let v = match property {
            "PI" => core::f64::consts::PI,
            "E" => core::f64::consts::E,
            "LN2" => core::f64::consts::LN_2,
            "LN10" => core::f64::consts::LN_10,
            "LOG2E" => core::f64::consts::LOG2_E,
            "LOG10E" => core::f64::consts::LOG10_E,
            "SQRT2" => core::f64::consts::SQRT_2,
            "SQRT1_2" => core::f64::consts::FRAC_1_SQRT_2,
            _ => return Ok(None),
        };
        Ok(Some(Val::Num(gen.context.f64_type().const_float(v))))
    }
}
