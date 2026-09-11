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
        let v = self.to_number(compiled)?;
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
            Expression::BinaryExpression(be) => self.compile_binary(be),
            Expression::LogicalExpression(le) => self.compile_logical(le).map(Val::Num),
            Expression::UnaryExpression(ue) => self.compile_unary(ue).map(Val::Num),
            Expression::SequenceExpression(se) => {
                // Comma operator: evaluate all, yield the last.
                let mut last = Val::Num(self.const_f64(0.0));
                for e in se.expressions.iter() {
                    last = self.compile_expression(e)?;
                }
                Ok(last)
            }
            // TypeScript erasures (zero-cost): `x as T`, `satisfies`, `!`.
            Expression::TSAsExpression(e) => self.compile_expression(&e.expression),
            Expression::TSSatisfiesExpression(e) => self.compile_expression(&e.expression),
            Expression::TSNonNullExpression(e) => self.compile_expression(&e.expression),
            Expression::TSTypeAssertion(e) => self.compile_expression(&e.expression),
            Expression::ParenthesizedExpression(pe) => self.compile_expression(&pe.expression),
            Expression::AssignmentExpression(ae) => self.compile_assignment(ae),
            Expression::UpdateExpression(ue) => self.compile_update(ue).map(Val::Num),
            Expression::CallExpression(ce) => self.compile_call(ce),
            // `await e` — value extraction + microtask checkpoint.
            // Phase 1 never truly suspends (no pending IO exists yet),
            // so this is valid inside loops and branches too.
            Expression::AwaitExpression(ae) => {
                promise::lower_await(self, &ae.argument).map(Val::Num)
            }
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
                    // `new Array(n | ...items)` (call form handled in compile_call).
                    "Array" => array::array_ctor(self, &ne.arguments),
                    // `new Promise(executor)` needs closures for the
                    // executor — loud today, planned with closures.
                    "Promise" => {
                        anyhow::bail!("new Promise(executor) needs closures (use async functions + Promise.resolve)")
                    }
                    "Set" => collections::lower_new_set(self, &ne.arguments),
                    "Map" => collections::lower_new_map(self, &ne.arguments),
                    cname => class::lower_new(self, cname, &ne.arguments),
                },
                _ => anyhow::bail!("`new` supports class names only in V0"),
            },
            Expression::ComputedMemberExpression(cm) => {
                // Strings index to 1-char strings; arrays to numbers.
                match self.compile_expression(&cm.object)? {
                    Val::Str(base) => {
                        let idx = expect_num(
                            self.compile_expression(&cm.expression)?,
                            "index",
                        )?;
                        strvals::lower_index(self, base, idx).map(Val::Str)
                    }
                    _ => array::lower_load(self, cm).map(Val::Num),
                }
            }
            // `a?.b` / `a?.[i]` — null-tolerant access, uniform
            // `undefined` (0.0) on the null path, like everywhere else.
            Expression::ChainExpression(ce) => match &ce.expression {
                ChainElement::StaticMemberExpression(sm) => {
                    self.optional_static_load(&sm.object, sm.property.name.as_str())
                }
                ChainElement::ComputedMemberExpression(cm) => {
                    self.optional_index_load(&cm.object, &cm.expression)
                }
                ChainElement::CallExpression(c) => self.optional_call(c),
                ChainElement::TSNonNullExpression(n) => {
                    self.compile_expression(&n.expression)
                }
                _ => anyhow::bail!("unsupported chain element in V0"),
            },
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
                    // Const-enum members inline (`E.A` → double).
                    let key = format!("{}.{prop}", obj.name.as_str());
                    if let Some(v) = self.enum_consts.get(&key).copied() {
                        return Ok(Val::Num(self.const_f64(v)));
                    }
                }
                // Value-based dispatch: arrays/strings expose `.length`,
                // Sets/Maps expose `.size`, objects/classes expose
                // sealed fields.
                match self.compile_expression(&sm.object)? {
                    Val::Arr(_) if prop == "length" => {
                        array::lower_length(self, &sm.object).map(Val::Num)
                    }
                    Val::Arr(_) => {
                        anyhow::bail!("arrays expose only .length (use a[i] for elements)")
                    }
                    Val::Str(base) => {
                        if prop == "length" {
                            let (len, _) = strvals::load_parts(self, base)?;
                            let f = self
                                .builder
                                .build_unsigned_int_to_float(
                                    len,
                                    self.f64_ty(),
                                    "str.len.f",
                                )
                                .map_err(|e| anyhow!("len cvt: {e:?}"))?;
                            return Ok(Val::Num(f));
                        }
                        anyhow::bail!("strings expose only .length in expressions (methods need lowering)")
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
                    Val::Func(_) => {
                        anyhow::bail!("cannot read fields of a function")
                    }
                }
            }
            Expression::StringLiteral(s) => {
                strvals::lower_literal(self, s.value.as_str())
            }
            Expression::TemplateLiteral(t) => {
                if t.expressions.is_empty() {
                    // No interpolations: single static piece.
                    let text = t
                        .quasis
                        .first()
                        .and_then(|q| q.value.cooked.as_ref())
                        .map_or("", |s| s.as_str())
                        .to_string();
                    strvals::lower_literal(self, &text)
                } else {
                    self.lower_template_value(t)
                }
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
        // Locals shadow globals (closures capture nothing — a local `f`
        // holding a func id is a distinct binding from `function f`).
        if let Some(slot) = self.vars.get(name).copied() {
            return self.load_var(name, slot);
        }
        // Bare function reference decays to its id (`let g = foo`).
        if let Some(id) = self.func_ids.get(name).copied() {
            return Ok(Val::Func(self.const_f64(f64::from(id))));
        }
        anyhow::bail!("undefined variable `{name}`")
    }

    pub(crate) fn compile_binary(&mut self, be: &BinaryExpression<'_>) -> Result<Val<'ctx>> {
        // `in`: string key against a sealed shape folds to a constant.
        if be.operator == BinaryOperator::In {
            let key = match &be.left {
                Expression::StringLiteral(s) => s.value.as_str().to_string(),
                _ => anyhow::bail!("`in` needs a string key in V0 (no string values)"),
            };
            return match self.compile_expression(&be.right)? {
                Val::Obj { shape, .. } => {
                    let has = self.shapes[shape as usize].index(&key).is_some();
                    Ok(Val::Num(self.const_f64(f64::from(u8::from(has)))))
                }
                Val::Arr(_) => {
                    // Numeric index strings probe the length.
                    if let Ok(i) = key.parse::<i64>() {
                        if i < 0 {
                            return Ok(Val::Num(self.const_f64(0.0)));
                        }
                        let base =
                            array::expect_arr(self.compile_expression(&be.right)?, "in")?;
                        let len = array::len_value(self, base)?;
                        let ok = self
                            .builder
                            .build_int_compare(
                                inkwell::IntPredicate::ULT,
                                self.context.i64_type().const_int(i as u64, false),
                                len,
                                "in.idx",
                            )
                            .map_err(|e| anyhow!("in: {e:?}"))?;
                        return self
                            .builder
                            .build_unsigned_int_to_float(ok, self.f64_ty(), "in.f")
                            .map(Val::Num)
                            .map_err(|e| anyhow!("in: {e:?}"));
                    }
                    Ok(Val::Num(self.const_f64(0.0)))
                }
                Val::Str(_) => anyhow::bail!("cannot use `in` on a string"),
                Val::Func(_) => anyhow::bail!("function value not supported here"),
                Val::Num(_) => anyhow::bail!("cannot use `in` on a number"),
            };
        }
        if be.operator == BinaryOperator::Instanceof {
            anyhow::bail!("instanceof needs prototype chains (planned with dynamic shapes)");
        }
        // Compile both sides once (side effects preserved).
        let lv = self.compile_expression(&be.left)?;
        let rv = self.compile_expression(&be.right)?;
        // Function values: only identity comparison is meaningful.
        if matches!(lv, Val::Func(_)) || matches!(rv, Val::Func(_)) {
            match be.operator {
                BinaryOperator::Equality
                | BinaryOperator::StrictEquality
                | BinaryOperator::Inequality
                | BinaryOperator::StrictInequality => {
                    return self.func_identity_cmp(be.operator, lv, rv);
                }
                _ => anyhow::bail!("cannot apply operator to a function (only ==/=== compare identity)"),
            }
        }
        // Loose `==` / `!=`: full abstract equality (coercing).
        if matches!(
            be.operator,
            BinaryOperator::Equality | BinaryOperator::Inequality
        ) {
            return self.loose_eq(be.operator, lv, rv);
        }
        // Strict `===` / `!==` with references: pointer identity, no coercion.
        if matches!(
            be.operator,
            BinaryOperator::StrictEquality | BinaryOperator::StrictInequality
        ) {
            if matches!(lv, Val::Arr(_) | Val::Obj { .. })
                || matches!(rv, Val::Arr(_) | Val::Obj { .. })
                || matches!(lv, Val::Str(_))
                || matches!(rv, Val::Str(_))
            {
                return self.strict_eq(be.operator, lv, rv);
            }
        }
        // Bitwise / shifts: ToInt32/ToUint32 both sides, then integer ALU.
        // Native i32 ops, result back as f64 (spec: signed except `>>>`).
        if matches!(
            be.operator,
            BinaryOperator::BitwiseAnd
                | BinaryOperator::BitwiseOR
                | BinaryOperator::BitwiseXOR
                | BinaryOperator::ShiftLeft
                | BinaryOperator::ShiftRight
                | BinaryOperator::ShiftRightZeroFill
        ) {
            return self.compile_bitwise(be.operator, lv, rv);
        }
        // Any string/array/object side selects coercion semantics
        // (`+` concatenates via ToString; relational/arithmetic via
        // ToNumber — spec abstract operations).
        if matches!(lv, Val::Str(_) | Val::Arr(_) | Val::Obj { .. })
            || matches!(rv, Val::Str(_) | Val::Arr(_) | Val::Obj { .. })
        {
            return self.compile_string_binary(be.operator, lv, rv);
        }
        // `**` needs the pow intrinsic declared first (mutable borrow),
        // before touching the builder.
        if be.operator == BinaryOperator::Exponential {
            let l = expect_num(lv, "base")?;
            let r = expect_num(rv, "exponent")?;
            let pow = self.get_or_declare_pow()?;
            let call = self
                .builder
                .build_call(pow, &[l.into(), r.into()], "pow")
                .map_err(|e| anyhow!("pow call: {e:?}"))?;
            return match call.try_as_basic_value().basic() {
                Some(BasicValueEnum::FloatValue(f)) => Ok(Val::Num(f)),
                other => anyhow::bail!("pow did not return f64: {other:?}"),
            };
        }
        let l = expect_num(lv, "left")?;
        let r = expect_num(rv, "right")?;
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
        Ok(Val::Num(v))
    }

    /// Pointer identity (`arr === arr`, `obj === obj`): raw address compare.
    fn ptr_eq(
        &mut self,
        a: PointerValue<'ctx>,
        b: PointerValue<'ctx>,
    ) -> Result<inkwell::values::IntValue<'ctx>> {
        let i64t = self.context.i64_type();
        let ai = self
            .builder
            .build_ptr_to_int(a, i64t, "ptreq.a")
            .map_err(|e| anyhow!("ptreq: {e:?}"))?;
        let bi = self
            .builder
            .build_ptr_to_int(b, i64t, "ptreq.b")
            .map_err(|e| anyhow!("ptreq: {e:?}"))?;
        self.builder
            .build_int_compare(inkwell::IntPredicate::EQ, ai, bi, "ptreq")
            .map_err(|e| anyhow!("ptreq: {e:?}"))
    }

    /// Strict `===` / `!==`: no coercion. Same-kind compares by value /
    /// identity; mixed kinds are `false` / `true`.
    fn strict_eq(
        &mut self,
        op: BinaryOperator,
        lv: Val<'ctx>,
        rv: Val<'ctx>,
    ) -> Result<Val<'ctx>> {
        let is_eq = op == BinaryOperator::StrictEquality;
        let bit = match (lv, rv) {
            (Val::Num(a), Val::Num(b)) => self
                .builder
                .build_float_compare(FloatPredicate::OEQ, a, b, "seq")
                .map_err(|e| anyhow!("seq: {e:?}"))?,
            (Val::Str(a), Val::Str(b)) => strvals::str_eq(self, a, b)?,
            (Val::Arr(a), Val::Arr(b)) => self.ptr_eq(a, b)?,
            (Val::Obj { ptr: a, .. }, Val::Obj { ptr: b, .. }) => self.ptr_eq(a, b)?,
            (Val::Func(a), Val::Func(b)) => self
                .builder
                .build_float_compare(FloatPredicate::OEQ, a, b, "fseq")
                .map_err(|e| anyhow!("fseq: {e:?}"))?,
            _ => {
                let c = self.context.bool_type().const_int(u64::from(!is_eq), false);
                let f = self
                    .builder
                    .build_unsigned_int_to_float(c, self.f64_ty(), "sne.const")
                    .map_err(|e| anyhow!("sne: {e:?}"))?;
                return Ok(Val::Num(f));
            }
        };
        let out = if is_eq {
            bit
        } else {
            self.builder
                .build_not(bit, "sne.not")
                .map_err(|e| anyhow!("sne: {e:?}"))?
        };
        self.builder
            .build_unsigned_int_to_float(out, self.f64_ty(), "seq.f")
            .map(Val::Num)
            .map_err(|e| anyhow!("seq: {e:?}"))
    }

    /// Function identity (`f === g`): id compare; vs non-functions false.
    fn func_identity_cmp(
        &mut self,
        op: BinaryOperator,
        lv: Val<'ctx>,
        rv: Val<'ctx>,
    ) -> Result<Val<'ctx>> {
        match (lv, rv) {
            (Val::Func(a), Val::Func(b)) => {
                let is_eq = matches!(
                    op,
                    BinaryOperator::Equality | BinaryOperator::StrictEquality
                );
                let c = self
                    .builder
                    .build_float_compare(
                        if is_eq {
                            FloatPredicate::OEQ
                        } else {
                            FloatPredicate::ONE
                        },
                        a,
                        b,
                        "func.cmp",
                    )
                    .map_err(|e| anyhow!("func cmp: {e:?}"))?;
                self.builder
                    .build_unsigned_int_to_float(c, self.f64_ty(), "func.f")
                    .map(Val::Num)
                    .map_err(|e| anyhow!("func cvt: {e:?}"))
            }
            _ => {
                // Function vs non-function: `==`/`===` false, `!=`/`!==` true.
                let v = matches!(
                    op,
                    BinaryOperator::Inequality | BinaryOperator::StrictInequality
                );
                Ok(Val::Num(self.const_f64(f64::from(u8::from(v)))))
            }
        }
    }

    /// Loose `==` / `!=` (abstract equality):
    /// - same-kind → value/identity compare
    /// - `Str` vs `Num` → ToNumber(string)
    /// - `Arr`/`Obj` vs primitive → ToNumber(ToString(obj))
    /// - `Arr`/`Obj` vs `Arr`/`Obj` → reference identity (no coercion)
    fn loose_eq(
        &mut self,
        op: BinaryOperator,
        lv: Val<'ctx>,
        rv: Val<'ctx>,
    ) -> Result<Val<'ctx>> {
        let is_eq = op == BinaryOperator::Equality;
        let bit = match (lv, rv) {
            (Val::Num(a), Val::Num(b)) => self
                .builder
                .build_float_compare(FloatPredicate::OEQ, a, b, "eq")
                .map_err(|e| anyhow!("eq: {e:?}"))?,
            (Val::Str(a), Val::Str(b)) => strvals::str_eq(self, a, b)?,
            (Val::Arr(a), Val::Arr(b)) => self.ptr_eq(a, b)?,
            (Val::Obj { ptr: a, .. }, Val::Obj { ptr: b, .. }) => self.ptr_eq(a, b)?,
            (Val::Func(a), Val::Func(b)) => self
                .builder
                .build_float_compare(FloatPredicate::OEQ, a, b, "feq")
                .map_err(|e| anyhow!("feq: {e:?}"))?,
            // Cross-reference kinds are never equal (no ToNumber across refs).
            (Val::Arr(_), Val::Obj { .. })
            | (Val::Obj { .. }, Val::Arr(_))
            | (Val::Func(_), _)
            | (_, Val::Func(_)) => {
                self.context.bool_type().const_int(0, false)
            }
            // Mixed primitive/object: ToNumber both sides, then OEQ.
            _ => {
                let l = strvals::to_number_value(self, lv)?;
                let r = strvals::to_number_value(self, rv)?;
                self.builder
                    .build_float_compare(FloatPredicate::OEQ, l, r, "eq.num")
                    .map_err(|e| anyhow!("eq: {e:?}"))?
            }
        };
        let out = if is_eq {
            bit
        } else {
            self.builder
                .build_not(bit, "ne.not")
                .map_err(|e| anyhow!("ne: {e:?}"))?
        };
        self.builder
            .build_unsigned_int_to_float(out, self.f64_ty(), "eq.f")
            .map(Val::Num)
            .map_err(|e| anyhow!("eq cvt: {e:?}"))
    }

    /// Bitwise / shift operators via ToInt32/ToUint32 (float-only, no UB).
    fn compile_bitwise(
        &mut self,
        op: BinaryOperator,
        lv: Val<'ctx>,
        rv: Val<'ctx>,
    ) -> Result<Val<'ctx>> {
        let l = strvals::to_number_value(self, lv)?;
        let r = strvals::to_number_value(self, rv)?;
        self.compile_bitwise_operands(op, l, r)
    }

    /// Integer ALU on already-coerced operands (shared by `&` and `&=`).
    fn compile_bitwise_operands(
        &mut self,
        op: BinaryOperator,
        l: FloatValue<'ctx>,
        r: FloatValue<'ctx>,
    ) -> Result<Val<'ctx>> {
        let i32t = self.context.i32_type();
        let v: inkwell::values::IntValue<'ctx> = match op {
            BinaryOperator::BitwiseAnd => {
                let a = Self::to_int32(self, l)?;
                let b = Self::to_int32(self, r)?;
                self.builder
                    .build_and(a, b, "band")
                    .map_err(|e| anyhow!("&: {e:?}"))?
            }
            BinaryOperator::BitwiseOR => {
                let a = Self::to_int32(self, l)?;
                let b = Self::to_int32(self, r)?;
                self.builder
                    .build_or(a, b, "bor")
                    .map_err(|e| anyhow!("|: {e:?}"))?
            }
            BinaryOperator::BitwiseXOR => {
                let a = Self::to_int32(self, l)?;
                let b = Self::to_int32(self, r)?;
                self.builder
                    .build_xor(a, b, "bxor")
                    .map_err(|e| anyhow!("^: {e:?}"))?
            }
            BinaryOperator::ShiftLeft | BinaryOperator::ShiftRight => {
                let a = Self::to_int32(self, l)?;
                let b = Self::to_uint32(self, r)?;
                // Shift count mod 32 (spec: ToUint32 then & 31).
                let mask = i32t.const_int(31, false);
                let n = self
                    .builder
                    .build_and(b, mask, "sh.n")
                    .map_err(|e| anyhow!("shift: {e:?}"))?;
                if op == BinaryOperator::ShiftLeft {
                    self.builder
                        .build_left_shift(a, n, "shl")
                        .map_err(|e| anyhow!("<<: {e:?}"))?
                } else {
                    self.builder
                        .build_right_shift(a, n, true, "shr")
                        .map_err(|e| anyhow!(">>: {e:?}"))?
                }
            }
            BinaryOperator::ShiftRightZeroFill => {
                let a = Self::to_uint32(self, l)?;
                let b = Self::to_uint32(self, r)?;
                let mask = i32t.const_int(31, false);
                let n = self
                    .builder
                    .build_and(b, mask, "shz.n")
                    .map_err(|e| anyhow!("shift: {e:?}"))?;
                let s = self
                    .builder
                    .build_right_shift(a, n, false, "shrz")
                    .map_err(|e| anyhow!(">>>: {e:?}"))?;
                // `>>>` is the only bitwise op with unsigned result.
                return self
                    .builder
                    .build_unsigned_int_to_float(s, self.f64_ty(), "shrz.f")
                    .map(Val::Num)
                    .map_err(|e| anyhow!(">>> cvt: {e:?}"));
            }
            _ => unreachable!("bitwise guard"),
        };
        self.builder
            .build_signed_int_to_float(v, self.f64_ty(), "bit.f")
            .map(Val::Num)
            .map_err(|e| anyhow!("bit cvt: {e:?}"))
    }

    /// Binary operators with a string side (spec coercion rules).
    fn compile_string_binary(
        &mut self,
        op: BinaryOperator,
        lv: Val<'ctx>,
        rv: Val<'ctx>,
    ) -> Result<Val<'ctx>> {
        // `+` concatenates (ToString both sides).
        if op == BinaryOperator::Addition {
            let a = strvals::to_str_ptr(self, lv)?;
            let b = strvals::to_str_ptr(self, rv)?;
            return strvals::concat(self, a, b).map(Val::Str);
        }
        // `===`/`!==`/`==`/`!=` inside string coercion: delegate to the
        // canonical helpers (this path is a fallback; equality usually
        // returns before routing).
        if matches!(
            op,
            BinaryOperator::StrictEquality
                | BinaryOperator::StrictInequality
                | BinaryOperator::Equality
                | BinaryOperator::Inequality
        ) {
            let is_loose = matches!(
                op,
                BinaryOperator::Equality | BinaryOperator::Inequality
            );
            if is_loose {
                return self.loose_eq(op, lv, rv);
            }
            return self.strict_eq(op, lv, rv);
        }
        // Relational: ToPrimitive both sides first (objects/arrays
        // stringify), then both-strings → lexicographic, else ToNumber.
        if matches!(
            op,
            BinaryOperator::LessThan
                | BinaryOperator::LessEqualThan
                | BinaryOperator::GreaterThan
                | BinaryOperator::GreaterEqualThan
        ) {
            // ToPrimitive: Str stays, Num stays, Arr/Obj → Str.
            let lp = match lv {
                Val::Str(_) | Val::Num(_) => lv,
                v => {
                    let p = strvals::to_string(self, v)?;
                    Val::Str(p)
                }
            };
            let rp = match rv {
                Val::Str(_) | Val::Num(_) => rv,
                v => {
                    let p = strvals::to_string(self, v)?;
                    Val::Str(p)
                }
            };
            if let (Val::Str(a), Val::Str(b)) = (lp, rp) {
                let c = strvals::str_cmp_order(self, a, b, op)?;
                return Ok(Val::Num(c));
            }
            let l = strvals::to_number_value(self, lp)?;
            let r = strvals::to_number_value(self, rp)?;
            let pred = match op {
                BinaryOperator::LessThan => FloatPredicate::OLT,
                BinaryOperator::LessEqualThan => FloatPredicate::OLE,
                BinaryOperator::GreaterThan => FloatPredicate::OGT,
                _ => FloatPredicate::OGE,
            };
            let cmp = self
                .builder
                .build_float_compare(pred, l, r, "strcmp.num")
                .map_err(|e| anyhow!("cmp: {e:?}"))?;
            return self
                .builder
                .build_unsigned_int_to_float(cmp, self.f64_ty(), "bool2fp")
                .map(|f| Val::Num(f))
                .map_err(|e| anyhow!("bool2fp: {e:?}"));
        }
        // Arithmetic: ToNumber both sides, then the float op.
        let l = strvals::to_number_value(self, lv)?;
        let r = strvals::to_number_value(self, rv)?;
        let v = match op {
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
            BinaryOperator::Exponential => {
                let pow = self.get_or_declare_pow()?;
                let call = self
                    .builder
                    .build_call(pow, &[l.into(), r.into()], "pow")
                    .map_err(|e| anyhow!("pow call: {e:?}"))?;
                match call.try_as_basic_value().basic() {
                    Some(BasicValueEnum::FloatValue(f)) => f,
                    other => anyhow::bail!("pow did not return f64: {other:?}"),
                }
            }
            _ => anyhow::bail!("unsupported string binary operator: {op:?}"),
        };
        Ok(Val::Num(v))
    }

    pub(crate) fn compile_logical(&mut self, le: &LogicalExpression<'_>) -> Result<FloatValue<'ctx>> {
        let parent = self.current_fn()?;
        let compiled_lhs = self.compile_expression(&le.left)?;
        let lhs = self.to_number(compiled_lhs)?;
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
                let rhs = self.to_number(compiled_rhs)?;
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
                let rhs = self.to_number(compiled_rhs)?;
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
                let rhs = self.to_number(compiled_rhs)?;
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
        // `void e` evaluates and yields undefined; `delete` needs dynamic shapes.
        match ue.operator {
            UnaryOperator::Void => {
                self.compile_expression(&ue.argument)?;
                return Ok(self.const_f64(0.0));
            }
            UnaryOperator::Typeof => {
                // Native `typeof` as a number tag (no string alloc):
                // number=0, string=1, object/array=2, function=3, undefined=4.
                // Console `typeof x` keeps its string form; value contexts
                // use this tag (comparable with `===`).
                // `typeof undeclared` is "undefined" (tag 4), never a throw.
                if let Expression::Identifier(id) = &ue.argument {
                    let n = id.name.as_str();
                    if !self.vars.contains_key(n)
                        && !self.functions.contains_key(n)
                        && !self.func_ids.contains_key(n)
                        && !["undefined", "NaN", "Infinity"].contains(&n)
                    {
                        return Ok(self.const_f64(4.0));
                    }
                }
                let v = self.compile_expression(&ue.argument)?;
                let tag = match v {
                    Val::Num(_) => 0.0,
                    Val::Str(_) => 1.0,
                    Val::Arr(_) | Val::Obj { .. } => 2.0,
                    Val::Func(_) => 3.0,
                };
                return Ok(self.const_f64(tag));
            }
            UnaryOperator::Delete => {
                anyhow::bail!("delete needs dynamic shapes (sealed shapes can't shrink)")
            }
            _ => {}
        }
        // `~x` works on any value via ToInt32 (strings parse, objects NaN→0).
        if ue.operator == UnaryOperator::BitwiseNot {
            let v = self.compile_expression(&ue.argument)?;
            let n = strvals::to_number_value(self, v)?;
            let i = Self::to_int32(self, n)?;
            let not = self
                .builder
                .build_not(i, "bnot")
                .map_err(|e| anyhow!("~: {e:?}"))?;
            return self
                .builder
                .build_signed_int_to_float(not, self.f64_ty(), "bnot.f")
                .map_err(|e| anyhow!("~ cvt: {e:?}"));
        }
        // `-x` / `+x` / `!x` coerce via ToNumber (spec: `-"1"` → -1).
        let arg = self.compile_expression(&ue.argument)?;
        let v = strvals::to_number_value(self, arg)?;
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

    /// ECMA ToInt32 via float ops only (no UB on NaN/Inf/large):
    /// non-finite → 0, else `mod 2^32` → reinterpret as signed.
    pub(crate) fn to_int32(
        gen: &mut Gen<'ctx>,
        v: FloatValue<'ctx>,
    ) -> Result<inkwell::values::IntValue<'ctx>> {
        let f64t = gen.context.f64_type();
        let i32t = gen.context.i32_type();
        // non-finite check: `v - v != 0` iff NaN or ±Inf.
        let diff = gen
            .builder
            .build_float_sub(v, v, "i32.diff")
            .map_err(|e| anyhow!("i32: {e:?}"))?;
        let bad = gen
            .builder
            .build_float_compare(
                FloatPredicate::UNE,
                diff,
                f64t.const_float(0.0),
                "i32.bad",
            )
            .map_err(|e| anyhow!("i32: {e:?}"))?;
        // `frem(v, 2^32)` fits in i64; NaN/Inf paths select 0 below.
        let two32 = f64t.const_float(4294967296.0);
        let m = gen
            .builder
            .build_float_rem(v, two32, "i32.mod")
            .map_err(|e| anyhow!("i32: {e:?}"))?;
        // Positive mod in [0, 2^32).
        let neg = gen
            .builder
            .build_float_compare(
                FloatPredicate::OLT,
                m,
                f64t.const_float(0.0),
                "i32.neg",
            )
            .map_err(|e| anyhow!("i32: {e:?}"))?;
        let adj = gen
            .builder
            .build_float_add(m, two32, "i32.adj")
            .map_err(|e| anyhow!("i32: {e:?}"))?;
        // Select without branching: pick adj when m<0 (and finite).
        let mpos_any = gen
            .builder
            .build_select(neg, adj, m, "i32.pos")
            .map_err(|e| anyhow!("i32: {e:?}"))?;
        let mpos = match mpos_any {
            BasicValueEnum::FloatValue(f) => f,
            other => anyhow::bail!("i32 pos not f64: {other:?}"),
        };
        let zero_f = f64t.const_float(0.0);
        let picked_any = gen
            .builder
            .build_select(bad, zero_f, mpos, "i32.finite")
            .map_err(|e| anyhow!("i32: {e:?}"))?;
        let picked = match picked_any {
            BasicValueEnum::FloatValue(f) => f,
            other => anyhow::bail!("i32 picked not f64: {other:?}"),
        };
        // Bit pattern is the u32 value; i32 reinterprets (two's complement).
        gen.builder
            .build_float_to_unsigned_int(picked, i32t, "i32.u")
            .map_err(|e| anyhow!("i32 cvt: {e:?}"))
    }

    /// ECMA ToUint32 (same as ToInt32 but unsigned reinterpretation).
    pub(crate) fn to_uint32(
        gen: &mut Gen<'ctx>,
        v: FloatValue<'ctx>,
    ) -> Result<inkwell::values::IntValue<'ctx>> {
        // Identical bit derivation; only the *use* (sitofp vs uitofp,
        // ashr vs lshr) differs at call sites.
        Self::to_int32(gen, v)
    }

    pub(crate) fn compile_assignment(&mut self, ae: &AssignmentExpression<'_>) -> Result<Val<'ctx>> {
        // `a[i] = v` / `a[i] <op>= v` — checked index store.
        if let AssignmentTarget::ComputedMemberExpression(cm) = &ae.left {
            return array::lower_store(self, cm, ae.operator, &ae.right).map(Val::Num);
        }
        // `o.x = v` / `this.x = v` — sealed field store.
        // `a.length = n` truncates / zero-extends instead.
        if let AssignmentTarget::StaticMemberExpression(sm) = &ae.left {
            if sm.property.name.as_str() == "length" {
                if ae.operator != AssignmentOperator::Assign {
                    anyhow::bail!("compound assignment on length unsupported");
                }
                // Only arrays have `.length` here (Sets/Maps expose `.size`
                // as a load — writes to it are a compile error).
                let base = match self.compile_expression(&sm.object)? {
                    Val::Arr(p) => p,
                    Val::Obj { .. } => {
                        anyhow::bail!("cannot assign to .size (read-only accessor)")
                    }
                    Val::Str(_) => {
                        anyhow::bail!("cannot assign to .length (read-only)")
                    }
                    Val::Num(_) => anyhow::bail!("cannot assign to fields of a number"),
                    Val::Func(_) => anyhow::bail!("cannot assign to fields of a function"),
                };
                let rhs = expect_num(
                    self.compile_expression(&ae.right)?,
                    "length",
                )?;
                return array::set_length(self, base, rhs).map(Val::Num);
            }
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
        // Function rebinding (`f = foo`): ids only, never numbers.
        if slot.kind == ValKind::Func {
            if ae.operator != AssignmentOperator::Assign {
                anyhow::bail!("compound assignment on functions unsupported");
            }
            let rhs = match self.compile_expression(&ae.right)? {
                Val::Func(f) => f,
                _ => anyhow::bail!(
                    "cannot assign non-function to function `{target_name}`"
                ),
            };
            self.builder
                .build_store(slot.ptr, rhs)
                .map_err(|e| anyhow!("store {target_name}: {e:?}"))?;
            return Ok(Val::Func(rhs));
        }
        // String rebinding: `=` needs a string, `+=` concatenates ToString.
        if slot.kind == ValKind::Str {
            match ae.operator {
                AssignmentOperator::Assign => {
                    let rhs = match self.compile_expression(&ae.right)? {
                        Val::Str(p) => p,
                        _ => anyhow::bail!(
                            "cannot assign non-string to string `{target_name}`"
                        ),
                    };
                    self.builder
                        .build_store(slot.ptr, rhs)
                        .map_err(|e| anyhow!("store {target_name}: {e:?}"))?;
                    return Ok(Val::Str(rhs));
                }
                AssignmentOperator::Addition => {
                    let cur = match self.load_var(&target_name, slot)? {
                        Val::Str(p) => p,
                        _ => unreachable!("slot is Str"),
                    };
                    let rhs_v = self.compile_expression(&ae.right)?;
                    let rhs_p = strvals::to_str_ptr(self, rhs_v)?;
                    let out = strvals::concat(self, cur, rhs_p)?;
                    self.builder
                        .build_store(slot.ptr, out)
                        .map_err(|e| anyhow!("store {target_name}: {e:?}"))?;
                    return Ok(Val::Str(out));
                }
                _ => anyhow::bail!(
                    "only `=` and `+=` supported on strings (`{target_name}`)"
                ),
            }
        }
        // Logical assignment (`||=`, `&&=`, `??=`) keeps the LHS when it
        // decides, evaluating the RHS only on the taken branch (spec).
        if matches!(
            ae.operator,
            AssignmentOperator::LogicalOr
                | AssignmentOperator::LogicalAnd
                | AssignmentOperator::LogicalNullish
        ) {
            return self.compile_logical_assign(&target_name, slot, ae);
        }
        // Bitwise / shift compound assignment via the integer ALU.
        if matches!(
            ae.operator,
            AssignmentOperator::BitwiseAnd
                | AssignmentOperator::BitwiseOR
                | AssignmentOperator::BitwiseXOR
                | AssignmentOperator::ShiftLeft
                | AssignmentOperator::ShiftRight
                | AssignmentOperator::ShiftRightZeroFill
        ) {
            let cur_v = self.load_var(&target_name, slot)?;
            let rhs_v = self.compile_expression(&ae.right)?;
            let bop = match ae.operator {
                AssignmentOperator::BitwiseAnd => BinaryOperator::BitwiseAnd,
                AssignmentOperator::BitwiseOR => BinaryOperator::BitwiseOR,
                AssignmentOperator::BitwiseXOR => BinaryOperator::BitwiseXOR,
                AssignmentOperator::ShiftLeft => BinaryOperator::ShiftLeft,
                AssignmentOperator::ShiftRight => BinaryOperator::ShiftRight,
                _ => BinaryOperator::ShiftRightZeroFill,
            };
            // Reuse the binary path (ToNumber + int ALU) without
            // re-compiling either side.
            let l = strvals::to_number_value(self, cur_v)?;
            let r = strvals::to_number_value(self, rhs_v)?;
            let out = match self.compile_bitwise_operands(bop, l, r)? {
                Val::Num(f) => f,
                _ => unreachable!("bitwise yields numbers"),
            };
            self.builder
                .build_store(slot.ptr, out)
                .map_err(|e| anyhow!("store {target_name}: {e:?}"))?;
            return Ok(Val::Num(out));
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
            AssignmentOperator::Exponential => {
                let cur = expect_num(self.load_var(&target_name, slot)?, "lhs")?;
                let pow = self.get_or_declare_pow()?;
                let call = self
                    .builder
                    .build_call(pow, &[cur.into(), rhs.into()], "powassign")
                    .map_err(|e| anyhow!("**: {e:?}"))?;
                match call.try_as_basic_value().basic() {
                    Some(BasicValueEnum::FloatValue(f)) => f,
                    other => anyhow::bail!("pow did not return f64: {other:?}"),
                }
            }
            _ => anyhow::bail!("unsupported assignment operator in V0: {:?}", ae.operator),
        };
        self.builder
            .build_store(slot.ptr, new_v)
            .map_err(|e| anyhow!("store {target_name}: {e:?}"))?;
        Ok(Val::Num(new_v))
    }

    /// `a ||= b` / `a &&= b` / `a ??= b` with branchy RHS evaluation.
    /// `??=` matches our `??` (0/NaN count as nullish on numbers).
    pub(crate) fn compile_logical_assign(
        &mut self,
        target_name: &str,
        slot: VarSlot<'ctx>,
        ae: &AssignmentExpression<'_>,
    ) -> Result<Val<'ctx>> {
        if slot.kind != ValKind::Num {
            anyhow::bail!("logical assignment needs a number binding");
        }
        let parent = self.current_fn()?;
        let cur = expect_num(self.load_var(target_name, slot)?, "lhs")?;
        let zero = self.const_f64(0.0);
        let t = self
            .builder
            .build_float_compare(FloatPredicate::ONE, cur, zero, "logassign.t")
            .map_err(|e| anyhow!("logical assign: {e:?}"))?;
        let lhs_end = self.builder.get_insert_block().expect("in block");
        let rhs_bb = self.context.append_basic_block(parent, "logassign.rhs");
        let merge_bb = self.context.append_basic_block(parent, "logassign.merge");
        // ||= / ??=: keep lhs when truthy; &&=: keep lhs when falsy.
        let keep_on_truthy = !matches!(ae.operator, AssignmentOperator::LogicalAnd);
        // Branch to eval when the operator says so; else merge with cur.
        if keep_on_truthy {
            self.builder
                .build_conditional_branch(t, merge_bb, rhs_bb)
                .map_err(|e| anyhow!("logical assign: {e:?}"))?;
        } else {
            self.builder
                .build_conditional_branch(t, rhs_bb, merge_bb)
                .map_err(|e| anyhow!("logical assign: {e:?}"))?;
        }
        self.builder.position_at_end(rhs_bb);
        let rhs = expect_num(self.compile_expression(&ae.right)?, "rhs")?;
        self.builder
            .build_store(slot.ptr, rhs)
            .map_err(|e| anyhow!("store {target_name}: {e:?}"))?;
        self.builder
            .build_unconditional_branch(merge_bb)
            .map_err(|e| anyhow!("logical assign: {e:?}"))?;
        let rhs_end = self.builder.get_insert_block().expect("rhs end");
        self.builder.position_at_end(merge_bb);
        let phi = self
            .builder
            .build_phi(self.f64_ty(), "logassign.phi")
            .map_err(|e| anyhow!("logical assign phi: {e:?}"))?;
        phi.add_incoming(&[(&cur, lhs_end), (&rhs, rhs_end)]);
        match phi.as_basic_value() {
            BasicValueEnum::FloatValue(f) => Ok(Val::Num(f)),
            other => anyhow::bail!("logical assign phi not f64: {other:?}"),
        }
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
            ValKind::Func => {
                let v = self
                    .builder
                    .build_load(self.f64_ty(), slot.ptr, name)
                    .map_err(|e| anyhow!("load {name}: {e:?}"))?;
                match v {
                    BasicValueEnum::FloatValue(f) => Ok(Val::Func(f)),
                    other => anyhow::bail!("variable {name} is not f64: {other:?}"),
                }
            }
            ValKind::Arr | ValKind::Obj | ValKind::Str => {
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
                        } else if slot.kind == ValKind::Str {
                            Ok(Val::Str(p))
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
        // Keyword receivers intercept before value dispatch (`Object`,
        // `Array`, `Promise` are keywords, not bindings).
        if let Expression::StaticMemberExpression(sm) = &ce.callee {
            if let Expression::Identifier(obj) = &sm.object {
                if obj.name.as_str() == "Object" && sm.property.name.as_str() == "assign" {
                    return object::lower_assign(self, &ce.arguments);
                }
                if obj.name.as_str() == "Promise" {
                    return promise::lower_static(self, sm.property.name.as_str(), &ce.arguments);
                }
                if obj.name.as_str() == "Array" && sm.property.name.as_str() == "isArray" {
                    if ce.arguments.len() != 1 {
                        anyhow::bail!("Array.isArray takes 1 argument");
                    }
                    let e = argument_to_expression(&ce.arguments[0])?;
                    let is_arr = matches!(self.compile_expression(e)?, Val::Arr(_));
                    return Ok(Val::Num(self.const_f64(f64::from(u8::from(is_arr)))));
                }
            }
        }
        // `Array(...)` call form (constructor without `new`).
        if let Expression::Identifier(id) = &ce.callee {
            if id.name.as_str() == "Array" {
                return array::array_ctor(self, &ce.arguments);
            }
        }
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
                    self.dispatch_method(ptr, shape, method, &ce.arguments)
                }
                Val::Arr(base) => {
                    array::lower_array_method(self, base, method, &ce.arguments)
                }
                Val::Str(base) => {
                    strvals::lower_str_method(self, base, method, &ce.arguments)
                }
                Val::Num(_) => anyhow::bail!("cannot call methods on a number"),
                Val::Func(_) => anyhow::bail!("cannot call methods on a function"),
            };
        }
        // print(...) bare alias for console.log.
        if let Expression::Identifier(id) = &ce.callee {
            if id.name.as_str() == "print" {
                if let Some(v) = lower_global(self, "console", "log", ce)? {
                    return Ok(v);
                }
            }
            // Host predicates (no runtime needed): isNaN / isFinite.
            if matches!(id.name.as_str(), "isNaN" | "isFinite") {
                if ce.arguments.len() != 1 {
                    anyhow::bail!("{} takes 1 argument", id.name.as_str());
                }
                let e = argument_to_expression(&ce.arguments[0])?;
                let v = expect_num(self.compile_expression(e)?, id.name.as_str())?;
                let is_nan = self
                    .builder
                    .build_float_compare(
                        FloatPredicate::UNO,
                        v,
                        v,
                        "global.pred",
                    )
                    .map_err(|e| anyhow!("predicate: {e:?}"))?;
                let bit = if id.name.as_str() == "isNaN" {
                    is_nan
                } else {
                    self.builder
                        .build_not(is_nan, "pred.not")
                        .map_err(|e| anyhow!("predicate: {e:?}"))?
                };
                let f = self
                    .builder
                    .build_unsigned_int_to_float(bit, self.f64_ty(), "pred.f")
                    .map_err(|e| anyhow!("predicate: {e:?}"))?;
                return Ok(Val::Num(f));
            }
            // eval() would need runtime code compilation — never silent.
            if id.name.as_str() == "eval" {
                anyhow::bail!("eval() needs runtime code compilation (not in AOT)");
            }
            // Timers + microtasks (bare-function globals).
            if id.name.as_str() == "setTimeout" {
                return crate::globals::timers::lower_set_timeout(self, &ce.arguments);
            }
            if id.name.as_str() == "clearTimeout" {
                return crate::globals::timers::lower_clear_timeout(self, &ce.arguments);
            }
            if id.name.as_str() == "queueMicrotask" {
                return crate::globals::timers::lower_queue_microtask(self, &ce.arguments);
            }
        }
        let callee_name = match &ce.callee {
            Expression::Identifier(id) => id.name.as_str().to_string(),
            _ => anyhow::bail!("only f(...) and console.*(...) calls supported in V0"),
        };
        // A Func-typed local shadows the global: indirect dispatch.
        // (Closures capture nothing — the id always names a top-level fn.)
        if matches!(
            self.vars.get(&callee_name),
            Some(s) if s.kind == ValKind::Func
        ) {
            return self.compile_indirect_call(&callee_name, ce);
        }
        self.compile_direct_call(&callee_name, ce)
    }

    /// Statically-dispatched `obj.method(args)` shared by `.` and `?.`.
    /// Methods always produce `double`.
    pub(crate) fn dispatch_method(
        &mut self,
        ptr: PointerValue<'ctx>,
        shape: u32,
        method: &str,
        args: &[Argument<'_>],
    ) -> Result<Val<'ctx>> {
        let class = self.shapes[shape as usize].class.clone();
        match class.as_deref() {
            Some("Set") => collections::lower_set_method(self, ptr, shape, method, args),
            Some("Map") => collections::lower_map_method(self, ptr, shape, method, args),
            Some("Promise") => promise::lower_method(self, ptr, shape, method, args),
            Some(c) => match c.strip_prefix("Generator$") {
                Some(gname) if method == "next" => {
                    if !args.is_empty() {
                        anyhow::bail!("next() takes no arguments in V0 (no sent values)");
                    }
                    generator::lower_next(self, gname, ptr)
                }
                Some(_) => {
                    anyhow::bail!("generators expose only next() in V0")
                }
                None => class::lower_method_call(self, ptr, shape, method, args),
            },
            None => {
                anyhow::bail!("object literals have no methods (use classes)")
            }
        }
    }

    /// Direct `name(args)` calls (plain, generator, and user functions).
    pub(crate) fn compile_direct_call(
        &mut self,
        callee_name: &str,
        ce: &CallExpression<'_>,
    ) -> Result<Val<'ctx>> {
        // Generator invocation builds state; the body runs on next().
        if self.generators.contains(callee_name) {
            return generator::lower_call(self, callee_name, &ce.arguments);
        }
        let fv = *self
            .functions
            .get(callee_name)
            .ok_or_else(|| {
                if self.vars.contains_key(callee_name) {
                    anyhow!("`{callee_name}` is a value, not a function (only function bindings are callable)")
                } else {
                    anyhow!("call to undefined function `{callee_name}`")
                }
            })?;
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
            let v = expect_num_or_func(self.compile_expression(e)?, "argument")?;
            args.push(v.into());
        }
        let call = self
            .builder
            .build_call(fv, &args, "call")
            .map_err(|e| anyhow!("call {callee_name}: {e:?}"))?;
        // Async functions return promise objects, never doubles.
        if self.async_fns.contains(callee_name) {
            let shape = promise::ensure_shape(self);
            return match call.try_as_basic_value().basic() {
                Some(BasicValueEnum::PointerValue(p)) => Ok(Val::Obj { ptr: p, shape }),
                other => anyhow::bail!("async function `{callee_name}` did not return ptr: {other:?}"),
            };
        }
        // Factories return function ids (same f64 slot, Func kind).
        if self.func_returns_func.contains(callee_name) {
            return match call.try_as_basic_value().basic() {
                Some(BasicValueEnum::FloatValue(f)) => Ok(Val::Func(f)),
                other => anyhow::bail!("function {callee_name} did not return f64: {other:?}"),
            };
        }
        match call.try_as_basic_value().basic() {
            Some(BasicValueEnum::FloatValue(f)) => Ok(Val::Num(f)),
            other => anyhow::bail!("function {callee_name} did not return f64: {other:?}"),
        }
    }

    /// Indirect `f(args)` where `f` is a Func-typed local: switch jump-table
    /// over every known function with matching arity. Native (LLVM lowers
    /// the switch to a jump table), inlinable per-target, traps on unknown id.
    pub(crate) fn compile_indirect_call(
        &mut self,
        var_name: &str,
        ce: &CallExpression<'_>,
    ) -> Result<Val<'ctx>> {
        let slot = *self
            .vars
            .get(var_name)
            .ok_or_else(|| anyhow!("call of undefined variable `{var_name}`"))?;
        let id_val = match self.load_var(var_name, slot)? {
            Val::Func(f) => f,
            _ => anyhow::bail!("`{var_name}` is not a function"),
        };
        let nargs = ce.arguments.len();
        // Materialize call-site args once (shared by every case).
        let mut args: Vec<BasicMetadataValueEnum> = Vec::new();
        for a in ce.arguments.iter() {
            let e = argument_to_expression(a)?;
            let v = expect_num_or_func(self.compile_expression(e)?, "argument")?;
            args.push(v.into());
        }
        // Candidate targets: plain (non-generator, non-async) functions
        // with this arity. Closures capture nothing, so every target is
        // a top-level function known at compile time.
        let mut targets: Vec<(String, u32)> = self
            .func_names
            .iter()
            .filter_map(|n| {
                let ar = *self.func_arity.get(n)?;
                if ar as usize != nargs
                    || self.generators.contains(n)
                    || self.async_fns.contains(n)
                {
                    return None;
                }
                Some((n.clone(), *self.func_ids.get(n)?))
            })
            .collect();
        targets.sort_by_key(|(_, id)| *id);
        if targets.is_empty() {
            anyhow::bail!(
                "no function takes {nargs} argument(s) (calling `{var_name}`)"
            );
        }
        // Result kind: Func only when every target returns a function;
        // otherwise Num. Mixed groups (a factory sharing arity with leaves)
        // type as Num — the common leaf-call case stays correct, and using
        // a factory id as a number (or vice versa) fails loudly at the use
        // site (`k(...)` on a Num binding), never silently.
        let n_func_ret = targets
            .iter()
            .filter(|(n, _)| self.func_returns_func.contains(n))
            .count();
        let returns_func = n_func_ret == targets.len();
        let parent = self.current_fn()?;
        let i32t = self.context.i32_type();
        let id32 = self
            .builder
            .build_float_to_unsigned_int(id_val, i32t, "find.id")
            .map_err(|e| anyhow!("func id: {e:?}"))?;
        let merge_bb = self.context.append_basic_block(parent, "find.merge");
        let trap_bb = self.context.append_basic_block(parent, "find.trap");
        let mut cases: Vec<(inkwell::values::IntValue<'ctx>, inkwell::basic_block::BasicBlock<'ctx>)> =
            Vec::with_capacity(targets.len());
        let mut case_blocks = Vec::with_capacity(targets.len());
        for _ in &targets {
            case_blocks.push(self.context.append_basic_block(parent, "find.case"));
        }
        for (v, b) in targets.iter().map(|(_, id)| i32t.const_int(*id as u64, false)).zip(case_blocks.iter()) {
            cases.push((v, *b));
        }
        // Switch needs `&[(IntValue, BasicBlock)]`.
        let case_refs: Vec<(inkwell::values::IntValue<'ctx>, inkwell::basic_block::BasicBlock<'ctx>)> =
            cases;
        self.builder
            .build_switch(id32, trap_bb, &case_refs)
            .map_err(|e| anyhow!("func switch: {e:?}"))?;
        // Trap on unknown id (loud, never silent fallthrough).
        self.builder.position_at_end(trap_bb);
        let trap = self.module.get_function("llvm.trap").ok_or_else(|| {
            anyhow!("llvm.trap missing (compiler bug)")
        })?;
        self.builder
            .build_call(trap, &[], "find.bad")
            .map_err(|e| anyhow!("trap: {e:?}"))?;
        self.builder
            .build_unreachable()
            .map_err(|e| anyhow!("unreachable: {e:?}"))?;
        // Each case: direct call, branch to merge with the result.
        let mut incoming: Vec<(
            FloatValue<'ctx>,
            inkwell::basic_block::BasicBlock<'ctx>,
        )> = Vec::with_capacity(targets.len());
        for ((name, _), bb) in targets.iter().zip(case_blocks.iter()) {
            self.builder.position_at_end(*bb);
            let fv = *self
                .functions
                .get(name)
                .ok_or_else(|| anyhow!("function `{name}` vanished (compiler bug)"))?;
            let call = self
                .builder
                .build_call(fv, &args, "find.call")
                .map_err(|e| anyhow!("call {name}: {e:?}"))?;
            let v = match call.try_as_basic_value().basic() {
                Some(BasicValueEnum::FloatValue(f)) => f,
                other => anyhow::bail!("function {name} did not return f64: {other:?}"),
            };
            let end = self.builder.get_insert_block().expect("case end");
            incoming.push((v, end));
            self.builder
                .build_unconditional_branch(merge_bb)
                .map_err(|e| anyhow!("case merge: {e:?}"))?;
        }
        self.builder.position_at_end(merge_bb);
        let phi = self
            .builder
            .build_phi(self.f64_ty(), "find.phi")
            .map_err(|e| anyhow!("phi: {e:?}"))?;
        let refs: Vec<(
            &dyn inkwell::values::BasicValue<'ctx>,
            inkwell::basic_block::BasicBlock<'ctx>,
        )> = incoming
            .iter()
            .map(|(v, b)| (v as &dyn inkwell::values::BasicValue<'ctx>, *b))
            .collect();
        phi.add_incoming(&refs);
        match phi.as_basic_value() {
            BasicValueEnum::FloatValue(f) => {
                if returns_func {
                    Ok(Val::Func(f))
                } else {
                    Ok(Val::Num(f))
                }
            }
            other => anyhow::bail!("func phi not f64: {other:?}"),
        }
    }

    /// Template literal as a value: fold static pieces + ToString parts.
    pub(crate) fn lower_template_value(
        &mut self,
        t: &TemplateLiteral<'_>,
    ) -> Result<Val<'ctx>> {
        // Start with the leading quasi (possibly empty).
        let mut acc = {
            let text = t
                .quasis
                .first()
                .and_then(|q| q.value.cooked.as_ref())
                .map_or("", |s| s.as_str());
            match strvals::lower_literal(self, text)? {
                Val::Str(p) => p,
                _ => unreachable!("literals are strings"),
            }
        };
        for (e, q) in t.expressions.iter().zip(t.quasis.iter().skip(1)) {
            let part = match e {
                Expression::StringLiteral(s) => {
                    match strvals::lower_literal(self, s.value.as_str())? {
                    Val::Str(p) => p,
                    _ => unreachable!("literals are strings"),
                }
                }
                _ => {
                    let v = self.compile_expression(e)?;
                    let p = strvals::to_string(self, v)?;
                    p
                }
            };
            acc = strvals::concat(self, acc, part)?;
            let cooked = q.value.cooked.as_ref().ok_or_else(|| {
                anyhow!("invalid escape in template literal")
            })?;
            if !cooked.as_str().is_empty() {
                let tail = match strvals::lower_literal(self, cooked.as_str())? {
                    Val::Str(p) => p,
                    _ => unreachable!("literals are strings"),
                };
                acc = strvals::concat(self, acc, tail)?;
            }
        }
        Ok(Val::Str(acc))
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
    /// `a?.b` — field load tolerant of a null base.
    pub(crate) fn optional_static_load(
        &mut self,
        obj: &Expression<'_>,
        prop: &str,
    ) -> Result<Val<'ctx>> {
        // Missing fields are also `undefined` under `?.` (plain JS
        // never throws on absent keys — only on null bases).
        if let Expression::Identifier(id) = obj {
            if let Some(slot) = self.vars.get(id.name.as_str()).copied() {
                if let Val::Obj { shape, .. } = self.load_var(id.name.as_str(), slot)? {
                    if self.shapes[shape as usize].index(prop).is_none() {
                        return Ok(Val::Num(self.const_f64(0.0)));
                    }
                }
            }
        }
        let base = match self.compile_expression(obj)? {
            Val::Num(_) => anyhow::bail!("cannot read fields of a number"),
            Val::Func(_) => anyhow::bail!("cannot read fields of a function"),
            Val::Arr(_) => {
                return array::lower_length(self, obj).map(Val::Num).map_err(|_| {
                    anyhow!("?. on arrays supports only .length in V0")
                });
            }
            Val::Str(base) => {
                // `s?.length` works; any other member is `undefined`.
                if prop == "length" {
                    let (len, _) = strvals::load_parts(self, base)?;
                    let f = self
                        .builder
                        .build_unsigned_int_to_float(len, self.f64_ty(), "str.len.f")
                        .map_err(|e| anyhow!("len cvt: {e:?}"))?;
                    return Ok(Val::Num(f));
                }
                return Ok(Val::Num(self.const_f64(0.0)));
            }
            Val::Obj { ptr, shape } => (ptr, shape),
        };
        // Null base → undefined (0.0); else the normal sealed load.
        let parent = self.current_fn()?;
        let some_bb = self.context.append_basic_block(parent, "opt.some");
        let none_bb = self.context.append_basic_block(parent, "opt.none");
        let merge_bb = self.context.append_basic_block(parent, "opt.merge");
        let i64t = self.context.i64_type();
        let addr = self
            .builder
            .build_ptr_to_int(base.0, i64t, "opt.addr")
            .map_err(|e| anyhow!("ptrtoint: {e:?}"))?;
        let is_null = self
            .builder
            .build_int_compare(
                inkwell::IntPredicate::EQ,
                addr,
                i64t.const_zero(),
                "opt.null",
            )
            .map_err(|e| anyhow!("null check: {e:?}"))?;
        self.builder
            .build_conditional_branch(is_null, none_bb, some_bb)
            .map_err(|e| anyhow!("opt br: {e:?}"))?;
        self.builder.position_at_end(none_bb);
        self.builder
            .build_unconditional_branch(merge_bb)
            .map_err(|e| anyhow!("opt merge: {e:?}"))?;
        let none_end = self.builder.get_insert_block().expect("none end");
        self.builder.position_at_end(some_bb);
        let v = object::lower_load_by_ptr(self, base.0, base.1, prop)?;
        self.builder
            .build_unconditional_branch(merge_bb)
            .map_err(|e| anyhow!("opt merge: {e:?}"))?;
        let some_end = self.builder.get_insert_block().expect("some end");
        self.builder.position_at_end(merge_bb);
        // Uniform undefined: numbers merge directly; references merge
        // as null pointers (still null → still safe downstream).
        match v {
            Val::Num(f) | Val::Func(f) => {
                let phi = self
                    .builder
                    .build_phi(self.f64_ty(), "opt.phi")
                    .map_err(|e| anyhow!("opt phi: {e:?}"))?;
                phi.add_incoming(&[(&self.const_f64(0.0), none_end), (&f, some_end)]);
                match phi.as_basic_value() {
                    BasicValueEnum::FloatValue(x) => Ok(Val::Num(x)),
                    other => anyhow::bail!("opt phi not f64: {other:?}"),
                }
            }
            Val::Arr(p) | Val::Obj { ptr: p, .. } | Val::Str(p) => {
                let ptr_ty = self.context.ptr_type(AddressSpace::default());
                let phi = self
                    .builder
                    .build_phi(ptr_ty, "opt.ptr")
                    .map_err(|e| anyhow!("opt phi: {e:?}"))?;
                phi.add_incoming(&[(&ptr_ty.const_null(), none_end), (&p, some_end)]);
                match phi.as_basic_value() {
                    BasicValueEnum::PointerValue(q) => match v {
                        Val::Arr(_) => Ok(Val::Arr(q)),
                        Val::Obj { shape, .. } => Ok(Val::Obj { ptr: q, shape }),
                        Val::Str(_) => Ok(Val::Str(q)),
                        Val::Num(_) | Val::Func(_) => unreachable!(),
                    },
                    other => anyhow::bail!("opt phi not ptr: {other:?}"),
                }
            }
        }
    }

    /// `a?.[i]` — index load tolerant of a null base.
    pub(crate) fn optional_index_load(
        &mut self,
        obj: &Expression<'_>,
        idx: &Expression<'_>,
    ) -> Result<Val<'ctx>> {
        let base = match self.compile_expression(obj)? {
            Val::Num(_) => anyhow::bail!("cannot index a number"),
            Val::Func(_) => anyhow::bail!("cannot index a function"),
            Val::Arr(p) => p,
            Val::Str(sptr) => {
                // `s?.[i]` shares the normal string index path (strings
                // from constructors are never null; uninit fields trap
                // on read like strict accesses).
                let idx_f = expect_num(self.compile_expression(idx)?, "index")?;
                return strvals::lower_index(self, sptr, idx_f).map(Val::Str);
            }
            Val::Obj { .. } => anyhow::bail!("?. indexing is for arrays (objects use ?.field)"),
        };
        let parent = self.current_fn()?;
        let some_bb = self.context.append_basic_block(parent, "opt.some");
        let none_bb = self.context.append_basic_block(parent, "opt.none");
        let merge_bb = self.context.append_basic_block(parent, "opt.merge");
        let i64t = self.context.i64_type();
        let addr = self
            .builder
            .build_ptr_to_int(base, i64t, "opt.addr")
            .map_err(|e| anyhow!("ptrtoint: {e:?}"))?;
        let is_null = self
            .builder
            .build_int_compare(
                inkwell::IntPredicate::EQ,
                addr,
                i64t.const_zero(),
                "opt.null",
            )
            .map_err(|e| anyhow!("null check: {e:?}"))?;
        self.builder
            .build_conditional_branch(is_null, none_bb, some_bb)
            .map_err(|e| anyhow!("opt br: {e:?}"))?;
        self.builder.position_at_end(none_bb);
        self.builder
            .build_unconditional_branch(merge_bb)
            .map_err(|e| anyhow!("opt merge: {e:?}"))?;
        let none_end = self.builder.get_insert_block().expect("none end");
        self.builder.position_at_end(some_bb);
        let idx_f = expect_num(self.compile_expression(idx)?, "index")?;
        let v = array::lower_load_by(self, base, idx_f)?;
        self.builder
            .build_unconditional_branch(merge_bb)
            .map_err(|e| anyhow!("opt merge: {e:?}"))?;
        let some_end = self.builder.get_insert_block().expect("some end");
        self.builder.position_at_end(merge_bb);
        let phi = self
            .builder
            .build_phi(self.f64_ty(), "opt.phi")
            .map_err(|e| anyhow!("opt phi: {e:?}"))?;
        phi.add_incoming(&[(&self.const_f64(0.0), none_end), (&v, some_end)]);
        match phi.as_basic_value() {
            BasicValueEnum::FloatValue(f) => Ok(Val::Num(f)),
            other => anyhow::bail!("opt phi not f64: {other:?}"),
        }
    }

    /// `f?.(args)` / `o.m?.(args)` — skip the call on nullish receivers.
    /// Callees always produce `double`, so the merge is trivial.
    pub(crate) fn optional_call(&mut self, c: &CallExpression<'_>) -> Result<Val<'ctx>> {
        // Direct `f?.()`: missing bindings are undefined, not errors.
        if let Expression::Identifier(id) = &c.callee {
            let name = id.name.as_str().to_string();
            let exists = self.vars.contains_key(&name)
                || self.functions.contains_key(&name)
                || self.generators.contains(&name);
            if !exists {
                return Ok(Val::Num(self.const_f64(0.0)));
            }
            // Present: normal call (functions can't be null in V0).
            return self.compile_direct_call(&name, c);
        }
        // `o.m?.()` / `o?.m()`: null receiver skips the call.
        // Strings route to their method table (constructor strings are
        // never null; null uninit fields trap loudly like strict reads).
        if let Expression::StaticMemberExpression(sm) = &c.callee {
            // Compile the receiver once (side effects happen exactly once).
            let recv = self.compile_expression(&sm.object)?;
            if let Val::Str(sptr) = recv {
                let method = sm.property.name.as_str();
                return strvals::lower_str_method(self, sptr, method, &c.arguments);
            }
            let method = sm.property.name.as_str().to_string();
            let base = match recv {
                Val::Num(_) => anyhow::bail!("cannot call methods on a number"),
                Val::Func(_) => anyhow::bail!("cannot call methods on a function"),
                Val::Arr(_) => {
                    anyhow::bail!("number[] has no methods in V0 (use a[i], a.length)")
                }
                Val::Obj { ptr, shape } => (ptr, shape),
                Val::Str(_) => unreachable!("handled above"),
            };
            let parent = self.current_fn()?;
            let some_bb = self.context.append_basic_block(parent, "opt.some");
            let none_bb = self.context.append_basic_block(parent, "opt.none");
            let merge_bb = self.context.append_basic_block(parent, "opt.merge");
            let i64t = self.context.i64_type();
            let addr = self
                .builder
                .build_ptr_to_int(base.0, i64t, "opt.addr")
                .map_err(|e| anyhow!("ptrtoint: {e:?}"))?;
            let is_null = self
                .builder
                .build_int_compare(
                    inkwell::IntPredicate::EQ,
                    addr,
                    i64t.const_zero(),
                    "opt.null",
                )
                .map_err(|e| anyhow!("null check: {e:?}"))?;
            self.builder
                .build_conditional_branch(is_null, none_bb, some_bb)
                .map_err(|e| anyhow!("opt br: {e:?}"))?;
            self.builder.position_at_end(none_bb);
            self.builder
                .build_unconditional_branch(merge_bb)
                .map_err(|e| anyhow!("opt merge: {e:?}"))?;
            let none_end = self.builder.get_insert_block().expect("none end");
            self.builder.position_at_end(some_bb);
            let v = expect_num(
                self.dispatch_method(base.0, base.1, &method, &c.arguments)?,
                "optional call",
            )?;
            self.builder
                .build_unconditional_branch(merge_bb)
                .map_err(|e| anyhow!("opt merge: {e:?}"))?;
            let some_end = self.builder.get_insert_block().expect("some end");
            self.builder.position_at_end(merge_bb);
            let phi = self
                .builder
                .build_phi(self.f64_ty(), "opt.phi")
                .map_err(|e| anyhow!("opt phi: {e:?}"))?;
            phi.add_incoming(&[(&self.const_f64(0.0), none_end), (&v, some_end)]);
            return match phi.as_basic_value() {
                BasicValueEnum::FloatValue(f) => Ok(Val::Num(f)),
                other => anyhow::bail!("opt phi not f64: {other:?}"),
            };
        }
        anyhow::bail!("unsupported optional call in V0")
    }
}
