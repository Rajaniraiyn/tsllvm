use super::*;

use crate::globals::lower_global;

impl<'ctx> Gen<'ctx> {
    // -- expressions ------------------------------------------------------

    /// Lower any numeric expression to `i1` truthiness (`!= 0.0`).
    pub(crate) fn truthy(
        &mut self,
        expr: &Expression<'_>,
        name: &str,
    ) -> Result<inkwell::values::IntValue<'ctx>> {
        let v = self.compile_expression(expr)?;
        let zero = self.const_f64(0.0);
        self.builder
            .build_float_compare(FloatPredicate::ONE, v, zero, name)
            .map_err(|e| anyhow!("truthy: {e:?}"))
    }

    pub(crate) fn compile_expression(&mut self, expr: &Expression<'_>) -> Result<FloatValue<'ctx>> {
        // Literal folding (OXC-side pruning, Zig-comptime style): fold
        // pure constant binops / unops / logicals before touching LLVM.
        // Literals themselves are not "folded" (avoids note spam).
        if matches!(
            expr,
            Expression::BinaryExpression(_)
                | Expression::UnaryExpression(_)
                | Expression::LogicalExpression(_)
        ) {
            if let Some(folded) = fold_const(expr) {
                self.prune_notes.push(format!("folded const expr → {folded}"));
                return Ok(self.const_f64(folded));
            }
        }
        match expr {
            Expression::NumericLiteral(n) => Ok(self.const_f64(n.value)),
            Expression::BooleanLiteral(b) => Ok(self.const_f64(f64::from(u8::from(b.value)))),
            Expression::NullLiteral(_) => Ok(self.const_f64(0.0)),
            Expression::Identifier(id) => self.compile_identifier(id.name.as_str()),
            Expression::BinaryExpression(be) => self.compile_binary(be),
            Expression::LogicalExpression(le) => self.compile_logical(le),
            Expression::UnaryExpression(ue) => self.compile_unary(ue),
            Expression::ParenthesizedExpression(pe) => self.compile_expression(&pe.expression),
            Expression::AssignmentExpression(ae) => self.compile_assignment(ae),
            Expression::UpdateExpression(ue) => self.compile_update(ue),
            Expression::CallExpression(ce) => self.compile_call(ce),
            Expression::ConditionalExpression(ce) => self.compile_conditional(ce),
            Expression::StringLiteral(_)
            | Expression::TemplateLiteral(_)
            | Expression::ArrayExpression(_)
            | Expression::ObjectExpression(_) => {
                anyhow::bail!("non-numeric values only allowed as console.* args in V0")
            }
            _ => anyhow::bail!("unsupported expression in V0: {}", expr_name(expr)),
        }
    }

    pub(crate) fn compile_identifier(&mut self, name: &str) -> Result<FloatValue<'ctx>> {
        if name == "undefined" {
            return Ok(self.const_f64(0.0));
        }
        if name == "NaN" {
            return Ok(self.const_f64(f64::NAN));
        }
        if name == "Infinity" {
            return Ok(self.const_f64(f64::INFINITY));
        }
        let ptr = *self
            .vars
            .get(name)
            .ok_or_else(|| anyhow!("undefined variable `{name}`"))?;
        let v = self
            .builder
            .build_load(self.f64_ty(), ptr, name)
            .map_err(|e| anyhow!("load {name}: {e:?}"))?;
        match v {
            BasicValueEnum::FloatValue(f) => Ok(f),
            other => anyhow::bail!("variable {name} is not f64: {other:?}"),
        }
    }

    pub(crate) fn compile_binary(&mut self, be: &BinaryExpression<'_>) -> Result<FloatValue<'ctx>> {
        // `**` needs the pow intrinsic declared first (mutable borrow),
        // before touching the builder.
        if be.operator == BinaryOperator::Exponential {
            let l = self.compile_expression(&be.left)?;
            let r = self.compile_expression(&be.right)?;
            let pow = self.get_or_declare_pow()?;
            let call = self
                .builder
                .build_call(pow, &[l.into(), r.into()], "pow")
                .map_err(|e| anyhow!("pow call: {e:?}"))?;
            return match call.try_as_basic_value().basic() {
                Some(BasicValueEnum::FloatValue(f)) => Ok(f),
                other => anyhow::bail!("pow did not return f64: {other:?}"),
            };
        }
        let l = self.compile_expression(&be.left)?;
        let r = self.compile_expression(&be.right)?;
        let v: FloatValue<'ctx> = match be.operator {
            BinaryOperator::Addition => self
                .builder
                .build_float_add(l, r, "add")
                .map_err(|e| anyhow!("add: {e:?}"))?,
            BinaryOperator::Subtraction => self
                .builder
                .build_float_sub(l, r, "sub")
                .map_err(|e| anyhow!("sub: {e:?}"))?,
            BinaryOperator::Multiplication => self
                .builder
                .build_float_mul(l, r, "mul")
                .map_err(|e| anyhow!("mul: {e:?}"))?,
            BinaryOperator::Division => self
                .builder
                .build_float_div(l, r, "div")
                .map_err(|e| anyhow!("div: {e:?}"))?,
            BinaryOperator::Remainder => self
                .builder
                .build_float_rem(l, r, "rem")
                .map_err(|e| anyhow!("rem: {e:?}"))?,
            BinaryOperator::Exponential => unreachable!("handled above"),
            op @ (BinaryOperator::LessThan
            | BinaryOperator::LessEqualThan
            | BinaryOperator::GreaterThan
            | BinaryOperator::GreaterEqualThan
            | BinaryOperator::Equality
            | BinaryOperator::Inequality
            | BinaryOperator::StrictEquality
            | BinaryOperator::StrictInequality) => {
                let pred = match op {
                    BinaryOperator::LessThan => FloatPredicate::OLT,
                    BinaryOperator::LessEqualThan => FloatPredicate::OLE,
                    BinaryOperator::GreaterThan => FloatPredicate::OGT,
                    BinaryOperator::GreaterEqualThan => FloatPredicate::OGE,
                    BinaryOperator::Equality | BinaryOperator::StrictEquality => {
                        FloatPredicate::OEQ
                    }
                    _ => FloatPredicate::ONE,
                };
                let cmp = self
                    .builder
                    .build_float_compare(pred, l, r, "cmp")
                    .map_err(|e| anyhow!("cmp: {e:?}"))?;
                self.builder
                    .build_unsigned_int_to_float(cmp, self.f64_ty(), "bool2fp")
                    .map_err(|e| anyhow!("bool2fp: {e:?}"))?
            }
            _ => anyhow::bail!("unsupported binary operator in V0: {:?}", be.operator),
        };
        Ok(v)
    }

    pub(crate) fn compile_logical(&mut self, le: &LogicalExpression<'_>) -> Result<FloatValue<'ctx>> {
        let parent = self.current_fn()?;
        let lhs = self.compile_expression(&le.left)?;
        let zero = self.const_f64(0.0);
        let one = self.const_f64(1.0);
        let lhs_bool = self
            .builder
            .build_float_compare(FloatPredicate::ONE, lhs, zero, "lhs.truthy")
            .map_err(|e| anyhow!("logical lhs: {e:?}"))?;
        let lhs_end = self.builder.get_insert_block().expect("in block");

        let rhs_bb = self.context.append_basic_block(parent, "logic.rhs");
        let merge_bb = self.context.append_basic_block(parent, "logic.merge");

        match le.operator {
            LogicalOperator::And => {
                // falsy lhs → 0 without evaluating rhs.
                self.builder
                    .build_conditional_branch(lhs_bool, rhs_bb, merge_bb)
                    .map_err(|e| anyhow!("and br: {e:?}"))?;
                self.builder.position_at_end(rhs_bb);
                let rhs = self.compile_expression(&le.right)?;
                let rhs_bool = self
                    .builder
                    .build_float_compare(FloatPredicate::ONE, rhs, zero, "rhs.truthy")
                    .map_err(|e| anyhow!("and rhs: {e:?}"))?;
                let rhs_f = self
                    .builder
                    .build_unsigned_int_to_float(rhs_bool, self.f64_ty(), "and.f")
                    .map_err(|e| anyhow!("and cvt: {e:?}"))?;
                self.builder
                    .build_unconditional_branch(merge_bb)
                    .map_err(|e| anyhow!("and merge: {e:?}"))?;
                let rhs_end = self.builder.get_insert_block().expect("rhs end");
                self.builder.position_at_end(merge_bb);
                let phi = self
                    .builder
                    .build_phi(self.f64_ty(), "and.phi")
                    .map_err(|e| anyhow!("and phi: {e:?}"))?;
                phi.add_incoming(&[(&zero, lhs_end), (&rhs_f, rhs_end)]);
                match phi.as_basic_value() {
                    BasicValueEnum::FloatValue(f) => Ok(f),
                    other => anyhow::bail!("and phi not f64: {other:?}"),
                }
            }
            LogicalOperator::Or => {
                self.builder
                    .build_conditional_branch(lhs_bool, merge_bb, rhs_bb)
                    .map_err(|e| anyhow!("or br: {e:?}"))?;
                self.builder.position_at_end(rhs_bb);
                let rhs = self.compile_expression(&le.right)?;
                let rhs_bool = self
                    .builder
                    .build_float_compare(FloatPredicate::ONE, rhs, zero, "rhs.truthy")
                    .map_err(|e| anyhow!("or rhs: {e:?}"))?;
                let rhs_f = self
                    .builder
                    .build_unsigned_int_to_float(rhs_bool, self.f64_ty(), "or.f")
                    .map_err(|e| anyhow!("or cvt: {e:?}"))?;
                self.builder
                    .build_unconditional_branch(merge_bb)
                    .map_err(|e| anyhow!("or merge: {e:?}"))?;
                let rhs_end = self.builder.get_insert_block().expect("rhs end");
                self.builder.position_at_end(merge_bb);
                let phi = self
                    .builder
                    .build_phi(self.f64_ty(), "or.phi")
                    .map_err(|e| anyhow!("or phi: {e:?}"))?;
                phi.add_incoming(&[(&one, lhs_end), (&rhs_f, rhs_end)]);
                match phi.as_basic_value() {
                    BasicValueEnum::FloatValue(f) => Ok(f),
                    other => anyhow::bail!("or phi not f64: {other:?}"),
                }
            }
            LogicalOperator::Coalesce => {
                // V0: `??` ≡ `||` on numbers (0/NaN are nullish).
                self.builder
                    .build_conditional_branch(lhs_bool, merge_bb, rhs_bb)
                    .map_err(|e| anyhow!("?? br: {e:?}"))?;
                self.builder.position_at_end(rhs_bb);
                let rhs = self.compile_expression(&le.right)?;
                self.builder
                    .build_unconditional_branch(merge_bb)
                    .map_err(|e| anyhow!("?? merge: {e:?}"))?;
                let rhs_end = self.builder.get_insert_block().expect("rhs end");
                self.builder.position_at_end(merge_bb);
                let phi = self
                    .builder
                    .build_phi(self.f64_ty(), "coalesce.phi")
                    .map_err(|e| anyhow!("?? phi: {e:?}"))?;
                phi.add_incoming(&[(&lhs, lhs_end), (&rhs, rhs_end)]);
                match phi.as_basic_value() {
                    BasicValueEnum::FloatValue(f) => Ok(f),
                    other => anyhow::bail!("?? phi not f64: {other:?}"),
                }
            }
        }
    }

    pub(crate) fn compile_unary(&mut self, ue: &UnaryExpression<'_>) -> Result<FloatValue<'ctx>> {
        let v = self.compile_expression(&ue.argument)?;
        match ue.operator {
            UnaryOperator::UnaryNegation => self
                .builder
                .build_float_neg(v, "neg")
                .map_err(|e| anyhow!("neg: {e:?}")),
            UnaryOperator::UnaryPlus => Ok(v),
            UnaryOperator::LogicalNot => {
                let zero = self.const_f64(0.0);
                let cmp = self
                    .builder
                    .build_float_compare(FloatPredicate::OEQ, v, zero, "not.cmp")
                    .map_err(|e| anyhow!("!: {e:?}"))?;
                self.builder
                    .build_unsigned_int_to_float(cmp, self.f64_ty(), "not.f")
                    .map_err(|e| anyhow!("! cvt: {e:?}"))
            }
            _ => anyhow::bail!("unsupported unary operator in V0: {:?}", ue.operator),
        }
    }

    pub(crate) fn compile_assignment(&mut self, ae: &AssignmentExpression<'_>) -> Result<FloatValue<'ctx>> {
        let target_name = match &ae.left {
            AssignmentTarget::AssignmentTargetIdentifier(id) => id.name.as_str().to_string(),
            _ => anyhow::bail!("only plain identifier assignment supported in V0"),
        };
        let rhs = self.compile_expression(&ae.right)?;
        let ptr = *self
            .vars
            .get(&target_name)
            .ok_or_else(|| anyhow!("assignment to undefined variable `{target_name}`"))?;
        let new_v = match ae.operator {
            AssignmentOperator::Assign => rhs,
            AssignmentOperator::Addition => {
                let cur = self.load_var(&target_name, ptr)?;
                self.builder
                    .build_float_add(cur, rhs, "addassign")
                    .map_err(|e| anyhow!("+=: {e:?}"))?
            }
            AssignmentOperator::Subtraction => {
                let cur = self.load_var(&target_name, ptr)?;
                self.builder
                    .build_float_sub(cur, rhs, "subassign")
                    .map_err(|e| anyhow!("-=: {e:?}"))?
            }
            AssignmentOperator::Multiplication => {
                let cur = self.load_var(&target_name, ptr)?;
                self.builder
                    .build_float_mul(cur, rhs, "mulassign")
                    .map_err(|e| anyhow!("*=: {e:?}"))?
            }
            AssignmentOperator::Division => {
                let cur = self.load_var(&target_name, ptr)?;
                self.builder
                    .build_float_div(cur, rhs, "divassign")
                    .map_err(|e| anyhow!("/=: {e:?}"))?
            }
            AssignmentOperator::Remainder => {
                let cur = self.load_var(&target_name, ptr)?;
                self.builder
                    .build_float_rem(cur, rhs, "remassign")
                    .map_err(|e| anyhow!("%=: {e:?}"))?
            }
            _ => anyhow::bail!("unsupported assignment operator in V0: {:?}", ae.operator),
        };
        self.builder
            .build_store(ptr, new_v)
            .map_err(|e| anyhow!("store {target_name}: {e:?}"))?;
        Ok(new_v)
    }

    pub(crate) fn load_var(&mut self, name: &str, ptr: PointerValue<'ctx>) -> Result<FloatValue<'ctx>> {
        let v = self
            .builder
            .build_load(self.f64_ty(), ptr, name)
            .map_err(|e| anyhow!("load {name}: {e:?}"))?;
        match v {
            BasicValueEnum::FloatValue(f) => Ok(f),
            other => anyhow::bail!("{name} is not f64: {other:?}"),
        }
    }

    pub(crate) fn compile_update(&mut self, ue: &UpdateExpression<'_>) -> Result<FloatValue<'ctx>> {
        let target_name = match &ue.argument {
            SimpleAssignmentTarget::AssignmentTargetIdentifier(id) => {
                id.name.as_str().to_string()
            }
            _ => anyhow::bail!("only identifier ++/-- supported in V0"),
        };
        let ptr = *self
            .vars
            .get(&target_name)
            .ok_or_else(|| anyhow!("update of undefined variable `{target_name}`"))?;
        let cur = self.load_var(&target_name, ptr)?;
        let one = self.const_f64(1.0);
        let next = match ue.operator {
            UpdateOperator::Increment => self
                .builder
                .build_float_add(cur, one, "inc")
                .map_err(|e| anyhow!("++: {e:?}"))?,
            UpdateOperator::Decrement => self
                .builder
                .build_float_sub(cur, one, "dec")
                .map_err(|e| anyhow!("--: {e:?}"))?,
        };
        self.builder
            .build_store(ptr, next)
            .map_err(|e| anyhow!("store {target_name}: {e:?}"))?;
        if ue.prefix { Ok(next) } else { Ok(cur) }
    }

    pub(crate) fn compile_conditional(&mut self, ce: &ConditionalExpression<'_>) -> Result<FloatValue<'ctx>> {
        let parent = self.current_fn()?;
        let cond = self.truthy(&ce.test, "tern.cond")?;
        let then_bb = self.context.append_basic_block(parent, "tern.then");
        let else_bb = self.context.append_basic_block(parent, "tern.else");
        let merge_bb = self.context.append_basic_block(parent, "tern.merge");
        self.builder
            .build_conditional_branch(cond, then_bb, else_bb)
            .map_err(|e| anyhow!("ternary br: {e:?}"))?;
        self.builder.position_at_end(then_bb);
        let then_v = self.compile_expression(&ce.consequent)?;
        self.builder
            .build_unconditional_branch(merge_bb)
            .map_err(|e| anyhow!("tern then: {e:?}"))?;
        let then_end = self.builder.get_insert_block().expect("then end");
        self.builder.position_at_end(else_bb);
        let else_v = self.compile_expression(&ce.alternate)?;
        self.builder
            .build_unconditional_branch(merge_bb)
            .map_err(|e| anyhow!("tern else: {e:?}"))?;
        let else_end = self.builder.get_insert_block().expect("else end");
        self.builder.position_at_end(merge_bb);
        let phi = self
            .builder
            .build_phi(self.f64_ty(), "tern.phi")
            .map_err(|e| anyhow!("tern phi: {e:?}"))?;
        phi.add_incoming(&[(&then_v, then_end), (&else_v, else_end)]);
        match phi.as_basic_value() {
            BasicValueEnum::FloatValue(f) => Ok(f),
            other => anyhow::bail!("ternary phi not f64: {other:?}"),
        }
    }

    pub(crate) fn compile_call(&mut self, ce: &CallExpression<'_>) -> Result<FloatValue<'ctx>> {
        // Native globals first (pluggable registry in `crate::globals`).
        if let Expression::StaticMemberExpression(sm) = &ce.callee {
            if let Expression::Identifier(obj) = &sm.object {
                if let Some(v) = lower_global(
                    self,
                    obj.name.as_str(),
                    sm.property.name.as_str(),
                    ce,
                )? {
                    return Ok(v);
                }
                anyhow::bail!(
                    "unknown global `{}` (known: console, or define `{}` as a function)",
                    obj.name.as_str(),
                    obj.name.as_str(),
                );
            }
        }
        // print(...) bare alias for console.log.
        if let Expression::Identifier(id) = &ce.callee {
            if id.name.as_str() == "print" {
                if let Some(v) = lower_global(self, "console", "log", ce)? {
                    return Ok(v);
                }
            }
        }
        let callee_name = match &ce.callee {
            Expression::Identifier(id) => id.name.as_str().to_string(),
            _ => anyhow::bail!("only f(...) and console.*(...) calls supported in V0"),
        };
        let fv = *self
            .functions
            .get(&callee_name)
            .ok_or_else(|| anyhow!("call to undefined function `{callee_name}`"))?;
        if ce.arguments.len() != fv.count_params() as usize {
            anyhow::bail!(
                "arity mismatch calling `{callee_name}`: expected {}, got {}",
                fv.count_params(),
                ce.arguments.len()
            );
        }
        let mut args: Vec<BasicMetadataValueEnum> = Vec::new();
        for a in ce.arguments.iter() {
            let e = argument_to_expression(a)?;
            let v = self.compile_expression(e)?;
            args.push(v.into());
        }
        let call = self
            .builder
            .build_call(fv, &args, "call")
            .map_err(|e| anyhow!("call {callee_name}: {e:?}"))?;
        match call.try_as_basic_value().basic() {
            Some(BasicValueEnum::FloatValue(f)) => Ok(f),
            other => anyhow::bail!("function {callee_name} did not return f64: {other:?}"),
        }
    }

    pub(crate) fn get_or_declare_pow(&mut self) -> Result<FunctionValue<'ctx>> {
        if let Some(f) = self.module.get_function("llvm.pow.f64") {
            return Ok(f);
        }
        let f64_ty = self.f64_ty();
        Ok(self.module.add_function(
            "llvm.pow.f64",
            f64_ty.fn_type(&[f64_ty.into(), f64_ty.into()], false),
            None,
        ))
    }
}
