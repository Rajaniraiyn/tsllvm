//! `Number` global: predicates + constants (all inline, no runtime).
//!
//! `Number.isNaN/isFinite/isInteger` lower to float compares;
//! constants (`MAX_SAFE_INTEGER`, …) inline as doubles.

use anyhow::{anyhow, Result};
use oxc_ast::ast::CallExpression;

use crate::codegen::{expect_num, argument_to_expression, Gen, Val};

use super::Global;

pub(crate) struct Number;

impl Number {
    fn one_arg<'ctx>(
        gen: &mut Gen<'ctx>,
        method: &str,
        call: &CallExpression<'_>,
    ) -> Result<inkwell::values::FloatValue<'ctx>> {
        if call.arguments.len() != 1 {
            anyhow::bail!("Number.{method} takes 1 argument");
        }
        let e = argument_to_expression(&call.arguments[0])?;
        expect_num(gen.compile_expression(e)?, &format!("Number.{method}"))
    }
}

impl Global for Number {
    fn object(&self) -> &'static str {
        "Number"
    }

    fn supports(&self, method: &str) -> bool {
        matches!(method, "isNaN" | "isFinite" | "isInteger")
    }

    fn supported_list(&self) -> &'static str {
        "isNaN/isFinite/isInteger (+ EPSILON/MAX_SAFE_INTEGER/… constants)"
    }

    fn lower<'ctx>(
        &self,
        gen: &mut Gen<'ctx>,
        method: &str,
        call: &CallExpression<'_>,
    ) -> Result<Val<'ctx>> {
        let v = Self::one_arg(gen, method, call)?;
        let bit = match method {
            // NaN is the only value unequal to itself.
            "isNaN" => gen
                .builder
                .build_float_compare(inkwell::FloatPredicate::UNO, v, v, "num.nan")
                .map_err(|e| anyhow!("isNaN: {e:?}"))?,
            // Finite = neither infinite nor NaN (ordered vs +∞ and -∞).
            "isFinite" => {
                let inf = gen.context.f64_type().const_float(f64::INFINITY);
                let ninf = gen.context.f64_type().const_float(f64::NEG_INFINITY);
                let ne_inf = gen
                    .builder
                    .build_float_compare(inkwell::FloatPredicate::ONE, v, inf, "num.ne.inf")
                    .map_err(|e| anyhow!("isFinite: {e:?}"))?;
                let ne_ninf = gen
                    .builder
                    .build_float_compare(inkwell::FloatPredicate::ONE, v, ninf, "num.ne.ninf")
                    .map_err(|e| anyhow!("isFinite: {e:?}"))?;
                gen.builder
                    .build_and(ne_inf, ne_ninf, "num.finite")
                    .map_err(|e| anyhow!("isFinite: {e:?}"))?
            }
            // Integer = finite and `trunc(v) == v`.
            "isInteger" => {
                let t = gen
                    .builder
                    .build_float_to_signed_int(
                        v,
                        gen.context.i64_type(),
                        "num.trunc.i",
                    )
                    .map_err(|e| anyhow!("isInteger: {e:?}"))?;
                let back = gen
                    .builder
                    .build_signed_int_to_float(t, gen.context.f64_type(), "num.trunc.f")
                    .map_err(|e| anyhow!("isInteger: {e:?}"))?;
                let same = gen
                    .builder
                    .build_float_compare(inkwell::FloatPredicate::OEQ, back, v, "num.same")
                    .map_err(|e| anyhow!("isInteger: {e:?}"))?;
                // Infinities truncate out-of-range (poison-ish) — require
                // finiteness too.
                let inf = gen.context.f64_type().const_float(f64::INFINITY);
                let finite = gen
                    .builder
                    .build_float_compare(inkwell::FloatPredicate::OLT, v, inf, "num.lt.inf")
                    .map_err(|e| anyhow!("isInteger: {e:?}"))?;
                let ninf = gen.context.f64_type().const_float(f64::NEG_INFINITY);
                let finite2 = gen
                    .builder
                    .build_float_compare(inkwell::FloatPredicate::OGT, v, ninf, "num.gt.ninf")
                    .map_err(|e| anyhow!("isInteger: {e:?}"))?;
                let finite = gen
                    .builder
                    .build_and(finite, finite2, "num.finite")
                    .map_err(|e| anyhow!("isInteger: {e:?}"))?;
                gen.builder
                    .build_and(same, finite, "num.int")
                    .map_err(|e| anyhow!("isInteger: {e:?}"))?
            }
            _ => unreachable!("guarded by supports()"),
        };
        let f = gen
            .builder
            .build_unsigned_int_to_float(bit, gen.context.f64_type(), "num.f")
            .map_err(|e| anyhow!("Number: {e:?}"))?;
        Ok(Val::Num(f))
    }

    fn member<'ctx>(&self, gen: &mut Gen<'ctx>, property: &str) -> Result<Option<Val<'ctx>>> {
        let v = match property {
            "EPSILON" => f64::EPSILON,
            "MAX_SAFE_INTEGER" => 9_007_199_254_740_991.0,
            "MIN_SAFE_INTEGER" => -9_007_199_254_740_991.0,
            "MAX_VALUE" => f64::MAX,
            "MIN_VALUE" => f64::MIN_POSITIVE,
            "POSITIVE_INFINITY" => f64::INFINITY,
            "NEGATIVE_INFINITY" => f64::NEG_INFINITY,
            "NaN" => f64::NAN,
            _ => return Ok(None),
        };
        Ok(Some(Val::Num(gen.context.f64_type().const_float(v))))
    }
}
