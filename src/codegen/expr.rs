use super::*;

use crate::globals::{lower_global, lower_member};

impl<'ctx> Gen<'ctx> {
    // -- expressions ------------------------------------------------------

    /// Lower any expression to `i1` truthiness (`!= 0.0`; arrays are
    /// truthy, matching JS where `[]` is truthy).
    pub(crate) fn truthy(
        &mut self,
        expr: &Expression<'_>,
        name: &str,
    ) -> Result<inkwell::values::IntValue<'ctx>> {
        let compiled = self.compile_expression(expr)?;
        let v = self.to_number(compiled);
        let zero = self.const_f64(0.0);
        self.builder
            .build_float_compare(FloatPredicate::ONE, v, zero, name)
            .map_err(|e| anyhow!("truthy: {e:?}"))
    }

    pub(crate) fn compile_expression(&mut self, expr: &Expression<'_>) -> Result<Val<'ctx>> {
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
                return Ok(Val::Num(self.const_f64(folded)));
            }
        }
        match expr {
            Expression::NumericLiteral(n) => Ok(Val::Num(self.const_f64(n.value))),
            Expression::BooleanLiteral(b) => {
                Ok(Val::Num(self.const_f64(f64::from(u8::from(b.value)))))
            }
            Expression::NullLiteral(_) => Ok(Val::Num(self.const_f64(0.0))),
            Expression::Identifier(id) => self.compile_identifier(id.name.as_str()),
            Expression::BinaryExpression(be) => self.compile_binary(be).map(Val::Num),
            Expression::LogicalExpression(le) => self.compile_logical(le).map(Val::Num),
            Expression::UnaryExpression(ue) => self.compile_unary(ue).map(Val::Num),
            Expression::ParenthesizedExpression(pe) => self.compile_expression(&pe.expression),
            Expression::AssignmentExpression(ae) => self.compile_assignment(ae),
            Expression::UpdateExpression(ue) => self.compile_update(ue).map(Val::Num),
            Expression::CallExpression(ce) => self.compile_call(ce),
            Expression::ConditionalExpression(ce) => {
                self.compile_conditional(ce).map(Val::Num)
            }
            Expression::ArrayExpression(ae) => array::lower_literal(self, ae).map(Val::Arr),
            Expression::ObjectExpression(oe) => {
                let (ptr, shape) = object::lower_literal(self, oe)?;
                Ok(Val::Obj { ptr, shape })
            }
            Expression::ThisExpression(_) => match (self.this_ptr, self.this_shape) {
                (Some(ptr), Some(shape)) => Ok(Val::Obj { ptr, shape }),
                _ => anyhow::bail!("`this` outside a class method"),
            },
            Expression::NewExpression(ne) => match &ne.callee {
                Expression::Identifier(id) => match id.name.as_str() {
                    // `new Object()` ≡ `{}` (sealed empty shape).
                    "Object" => {
                        if !ne.arguments.is_empty() {
                            anyhow::bail!("new Object(v) unsupported in V0 (use {{}} or {{...}})");
                        }
                        let shape_id = self.shapes.len() as u32;
                        self.shapes.push(shape::Shape {
                            fields: Vec::new(),
                            class: None,
                        });
                        let struct_ty = self.shapes[shape_id as usize].llvm_ty(self);
                        let size = struct_ty.size_of().expect("sized");
                        let base = heap::ts_alloc(self, size, "obj")?;
                        Ok(Val::Obj { ptr: base, shape: shape_id })
                    }
                    "Function" => {
                        anyhow::bail!("new Function(...) needs code evaluation (no eval in AOT)")
                    }
                    "Set" => collections::lower_new_set(self, &ne.arguments),
                    "Map" => collections::lower_new_map(self, &ne.arguments),
                    cname => class::lower_new(self, cname, &ne.arguments),
                },
                _ => anyhow::bail!("`new` supports class names only in V0"),
            },
            Expression::ComputedMemberExpression(cm) => {
                array::lower_load(self, cm).map(Val::Num)
            }
            Expression::StaticMemberExpression(sm) => {
                let prop = sm.property.name.as_str();
                // Standard entry guard: `if (import.meta.main) { … }`.
                // True in the bundle entry, false in dependencies —
                // constant-folded per module, so dead sides prune.
                if matches!(&sm.object, Expression::ImportMeta(_)) {
                    if prop == "main" {
                        return Ok(Val::Num(self.const_f64(f64::from(u8::from(
                            self.is_entry(),
                        )))));
                    }
                    anyhow::bail!("import.meta only exposes .main in V0");
                }
                // `Math.PI`, … (console.* never reaches here: call
                // callees are intercepted in `compile_call`).
                if let Expression::Identifier(obj) = &sm.object {
                    if crate::globals::is_global(obj.name.as_str()) {
                        if let Some(v) = lower_member(self, obj.name.as_str(), prop)? {
                            return Ok(v);
                        }
                        anyhow::bail!(
                            "unknown member `{}` on global `{}`",
                            prop,
                            obj.name.as_str()
                        );
                    }
                }
                // Value-based dispatch: arrays expose `.length`,
                // Sets/Maps expose `.size`, objects/classes expose
                // sealed fields.
                match self.compile_expression(&sm.object)? {
                    Val::Arr(_) if prop == "length" => {
                        array::lower_length(self, &sm.object).map(Val::Num)
                    }
                    Val::Arr(_) => {
                        anyhow::bail!("arrays expose only .length (use a[i] for elements)")
                    }
                    Val::Obj { ptr, shape } => {
                        let class = self.shapes[shape as usize].class.clone();
                        match (class.as_deref(), prop) {
                            (Some("Set") | Some("Map"), "size") => {
                                collections::lower_size(self, ptr, shape).map(Val::Num)
                            }
                            (Some("Set") | Some("Map"), _) => {
                                anyhow::bail!("use {prop}() as a method or .size")
                            }
                            _ => object::lower_load(self, &sm.object, prop),
                        }
                    }
                    Val::Num(_) => {
                        anyhow::bail!("cannot read fields of a number")
                    }
                }
            }
            Expression::StringLiteral(_)
            | Expression::TemplateLiteral(_) => {
                anyhow::bail!("strings are values only as console.* args in V0")
            }
            Expression::ImportMeta(_) => {
                anyhow::bail!("bare import.meta unsupported (use import.meta.main)")
            }
            // `import(x)` — the dynamic-import keyword form. Lowering entry
            // is reserved here so the future async module loader plugs in
            // without touching call sites; today it diagnoses precisely.
            Expression::ImportExpression(ie) => {
                let what = match &ie.source {
                    Expression::StringLiteral(s) => {
                        format!("import({:?})", s.value.as_str())
                    }
                    _ => "import(dynamic source)".to_string(),
                };
                if ie.phase.is_some() {
                    anyhow::bail!("{what}: deferred imports need the async loader (planned)");
                }
                if ie.options.is_some() {
                    anyhow::bail!("{what}: import options need the async loader (planned)");
                }
                anyhow::bail!("{what}: dynamic import() needs the async module loader (planned after async support — use static import)")
            }
            Expression::YieldExpression(_) => {
                anyhow::bail!("yield outside a generator body (or nested — keep yields top-level)")
            }
            _ => anyhow::bail!("unsupported expression in V0: {}", expr_name(expr)),
        }
    }

    pub(crate) fn compile_identifier(&mut self, name: &str) -> Result<Val<'ctx>> {
        if name == "undefined" {
            return Ok(Val::Num(self.const_f64(0.0)));
        }
        if name == "NaN" {
            return Ok(Val::Num(self.const_f64(f64::NAN)));
        }
        if name == "Infinity" {
            return Ok(Val::Num(self.const_f64(f64::INFINITY)));
        }
        let slot = *self
            .vars
            .get(name)
            .ok_or_else(|| anyhow!("undefined variable `{name}`"))?;
        self.load_var(name, slot)
    }

    pub(crate) fn compile_binary(&mut self, be: &BinaryExpression<'_>) -> Result<FloatValue<'ctx>> {
        // `**` needs the pow intrinsic declared first (mutable borrow),
        // before touching the builder.
        if be.operator == BinaryOperator::Exponential {
            let l = expect_num(self.compile_expression(&be.left)?, "base")?;
            let r = expect_num(self.compile_expression(&be.right)?, "exponent")?;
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
        let l = expect_num(self.compile_expression(&be.left)?, "left")?;
        let r = expect_num(self.compile_expression(&be.right)?, "right")?;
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
        let compiled_lhs = self.compile_expression(&le.left)?;
        let lhs = self.to_number(compiled_lhs);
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
                let compiled_rhs = self.compile_expression(&le.right)?;
                let rhs = self.to_number(compiled_rhs);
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
                let compiled_rhs = self.compile_expression(&le.right)?;
                let rhs = self.to_number(compiled_rhs);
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
                let compiled_rhs = self.compile_expression(&le.right)?;
                let rhs = self.to_number(compiled_rhs);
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
        let v = expect_num(
            self.compile_expression(&ue.argument)?,
            "unary operand",
        )?;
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

    pub(crate) fn compile_assignment(&mut self, ae: &AssignmentExpression<'_>) -> Result<Val<'ctx>> {
        // `a[i] = v` / `a[i] <op>= v` — checked index store.
        if let AssignmentTarget::ComputedMemberExpression(cm) = &ae.left {
            return array::lower_store(self, cm, ae.operator, &ae.right).map(Val::Num);
        }
        // `o.x = v` / `this.x = v` — sealed field store.
        if let AssignmentTarget::StaticMemberExpression(sm) = &ae.left {
            return object::lower_store(
                self,
                &sm.object,
                sm.property.name.as_str(),
                ae.operator,
                &ae.right,
            );
        }
        // `a[i] = v` handled above; anything else is out of scope.
        if !matches!(
            &ae.left,
            AssignmentTarget::AssignmentTargetIdentifier(_)
        ) {
            anyhow::bail!("only identifier and index assignment supported in V0");
        }
        let target_name = match &ae.left {
            AssignmentTarget::AssignmentTargetIdentifier(id) => id.name.as_str().to_string(),
            _ => unreachable!("checked above"),
        };
        let slot = *self
            .vars
            .get(&target_name)
            .ok_or_else(|| anyhow!("assignment to undefined variable `{target_name}`"))?;
        if self.using_stack.iter().any(|e| e.var == target_name) {
            anyhow::bail!("cannot reassign `using` binding `{target_name}` (const-like)");
        }
        // Rebinding a clean variable keeps the autofree hint.
        let rebind_stack = !self.escaped.contains(&target_name);
        // Array rebinding (`a = [1, 2]`) stores the struct pointer.
        if slot.kind == ValKind::Arr {
            if ae.operator != AssignmentOperator::Assign {
                anyhow::bail!("compound assignment on number[] unsupported in V0");
            }
            let rhs = match self.with_stack_hint(rebind_stack, |g| {
                g.compile_expression(&ae.right)
            })? {
                Val::Arr(p) => p,
                _ => {
                    anyhow::bail!("cannot assign non-array to number[] `{target_name}`")
                }
            };
            self.builder
                .build_store(slot.ptr, rhs)
                .map_err(|e| anyhow!("store {target_name}: {e:?}"))?;
            return Ok(Val::Arr(rhs));
        }
        // Object rebinding (`o = {...}`) requires the same sealed shape.
        if slot.kind == ValKind::Obj {
            if ae.operator != AssignmentOperator::Assign {
                anyhow::bail!("compound assignment on objects unsupported in V0");
            }
            let (ptr, shape) = match self.with_stack_hint(rebind_stack, |g| {
                g.compile_expression(&ae.right)
            })? {
                Val::Obj { ptr, shape } => (ptr, shape),
                _ => {
                    anyhow::bail!("cannot assign non-object to object `{target_name}`")
                }
            };
            if Some(shape) != slot.shape {
                anyhow::bail!("shape mismatch rebinding `{target_name}` (monomorphic bindings)");
            }
            self.builder
                .build_store(slot.ptr, ptr)
                .map_err(|e| anyhow!("store {target_name}: {e:?}"))?;
            return Ok(Val::Obj { ptr, shape });
        }
        let rhs = expect_num(self.compile_expression(&ae.right)?, "rhs")?;
        let new_v = match ae.operator {
            AssignmentOperator::Assign => rhs,
            AssignmentOperator::Addition => {
                let cur = expect_num(self.load_var(&target_name, slot)?, "lhs")?;
                self.builder
                    .build_float_add(cur, rhs, "addassign")
                    .map_err(|e| anyhow!("+=: {e:?}"))?
            }
            AssignmentOperator::Subtraction => {
                let cur = expect_num(self.load_var(&target_name, slot)?, "lhs")?;
                self.builder
                    .build_float_sub(cur, rhs, "subassign")
                    .map_err(|e| anyhow!("-=: {e:?}"))?
            }
            AssignmentOperator::Multiplication => {
                let cur = expect_num(self.load_var(&target_name, slot)?, "lhs")?;
                self.builder
                    .build_float_mul(cur, rhs, "mulassign")
                    .map_err(|e| anyhow!("*=: {e:?}"))?
            }
            AssignmentOperator::Division => {
                let cur = expect_num(self.load_var(&target_name, slot)?, "lhs")?;
                self.builder
                    .build_float_div(cur, rhs, "divassign")
                    .map_err(|e| anyhow!("/=: {e:?}"))?
            }
            AssignmentOperator::Remainder => {
                let cur = expect_num(self.load_var(&target_name, slot)?, "lhs")?;
                self.builder
                    .build_float_rem(cur, rhs, "remassign")
                    .map_err(|e| anyhow!("%=: {e:?}"))?
            }
            _ => anyhow::bail!("unsupported assignment operator in V0: {:?}", ae.operator),
        };
        self.builder
            .build_store(slot.ptr, new_v)
            .map_err(|e| anyhow!("store {target_name}: {e:?}"))?;
        Ok(Val::Num(new_v))
    }

    pub(crate) fn load_var(&mut self, name: &str, slot: VarSlot<'ctx>) -> Result<Val<'ctx>> {
        match slot.kind {
            ValKind::Num => {
                let v = self
                    .builder
                    .build_load(self.f64_ty(), slot.ptr, name)
                    .map_err(|e| anyhow!("load {name}: {e:?}"))?;
                match v {
                    BasicValueEnum::FloatValue(f) => Ok(Val::Num(f)),
                    other => anyhow::bail!("variable {name} is not f64: {other:?}"),
                }
            }
            ValKind::Arr | ValKind::Obj => {
                let v = self
                    .builder
                    .build_load(
                        self.context.ptr_type(AddressSpace::default()),
                        slot.ptr,
                        name,
                    )
                    .map_err(|e| anyhow!("load {name}: {e:?}"))?;
                match v {
                    BasicValueEnum::PointerValue(p) => {
                        if slot.kind == ValKind::Arr {
                            Ok(Val::Arr(p))
                        } else {
                            Ok(Val::Obj {
                                ptr: p,
                                shape: slot.shape.ok_or_else(|| {
                                    anyhow!("variable `{name}` lost its shape (compiler bug)")
                                })?,
                            })
                        }
                    }
                    other => anyhow::bail!("variable {name} is not ptr: {other:?}"),
                }
            }
        }
    }

    pub(crate) fn compile_update(&mut self, ue: &UpdateExpression<'_>) -> Result<FloatValue<'ctx>> {
        let target_name = match &ue.argument {
            SimpleAssignmentTarget::AssignmentTargetIdentifier(id) => {
                id.name.as_str().to_string()
            }
            _ => anyhow::bail!("only identifier ++/-- supported in V0"),
        };
        let slot = *self
            .vars
            .get(&target_name)
            .ok_or_else(|| anyhow!("update of undefined variable `{target_name}`"))?;
        let cur = expect_num(self.load_var(&target_name, slot)?, "lhs")?;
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
            .build_store(slot.ptr, next)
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
        let then_v = expect_num(
            self.compile_expression(&ce.consequent)?,
            "ternary branch",
        )?;
        self.builder
            .build_unconditional_branch(merge_bb)
            .map_err(|e| anyhow!("tern then: {e:?}"))?;
        let then_end = self.builder.get_insert_block().expect("then end");
        self.builder.position_at_end(else_bb);
        let else_v = expect_num(
            self.compile_expression(&ce.alternate)?,
            "ternary branch",
        )?;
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

    pub(crate) fn compile_call(&mut self, ce: &CallExpression<'_>) -> Result<Val<'ctx>> {
        // Native globals first (pluggable registry in `crate::globals`),
        // then statically-dispatched class methods.
        if let Expression::StaticMemberExpression(sm) = &ce.callee {
            let method = sm.property.name.as_str();
            if let Expression::Identifier(obj) = &sm.object {
                if crate::globals::is_global(obj.name.as_str()) {
                    if let Some(v) = lower_global(self, obj.name.as_str(), method, ce)? {
                        return Ok(v);
                    }
                    anyhow::bail!(
                        "unknown member `{method}` on global `{}`",
                        obj.name.as_str(),
                    );
                }
            }
            return match self.compile_expression(&sm.object)? {
                Val::Obj { ptr, shape } => {
                    let class = self.shapes[shape as usize].class.clone();
                    match class.as_deref() {
                        Some("Set") => collections::lower_set_method(
                            self,
                            ptr,
                            shape,
                            method,
                            &ce.arguments,
                        ),
                        Some("Map") => collections::lower_map_method(
                            self,
                            ptr,
                            shape,
                            method,
                            &ce.arguments,
                        ),
                        Some(c) => match c.strip_prefix("Generator$") {
                            Some(gname) if method == "next" => {
                                if !ce.arguments.is_empty() {
                                    anyhow::bail!("next() takes no arguments in V0 (no sent values)");
                                }
                                generator::lower_next(self, gname, ptr)
                            }
                            Some(_) => {
                                anyhow::bail!("generators expose only next() in V0")
                            }
                            None => class::lower_method_call(
                                self,
                                ptr,
                                shape,
                                method,
                                &ce.arguments,
                            ),
                        },
                        None => {
                            anyhow::bail!("object literals have no methods (use classes)")
                        }
                    }
                }
                Val::Arr(_) => {
                    anyhow::bail!("number[] has no methods in V0 (use a[i], a.length)")
                }
                Val::Num(_) => anyhow::bail!("cannot call methods on a number"),
            };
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
        // Generator invocation builds state; the body runs on next().
        if self.generators.contains(&callee_name) {
            return generator::lower_call(self, &callee_name, &ce.arguments);
        }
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
            let v = expect_num(self.compile_expression(e)?, "argument")?;
            args.push(v.into());
        }
        let call = self
            .builder
            .build_call(fv, &args, "call")
            .map_err(|e| anyhow!("call {callee_name}: {e:?}"))?;
        match call.try_as_basic_value().basic() {
            Some(BasicValueEnum::FloatValue(f)) => Ok(Val::Num(f)),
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
