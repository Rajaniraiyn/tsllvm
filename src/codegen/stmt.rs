use super::*;
use inkwell::values::{BasicValue, IntValue};

impl<'ctx> Gen<'ctx> {
    // -- statements -------------------------------------------------------

    pub(crate) fn compile_statement(&mut self, stmt: &Statement<'_>) -> Result<()> {
        match stmt {
            Statement::VariableDeclaration(decl) => self.compile_var_decl(decl),
            Statement::FunctionDeclaration(_)
            | Statement::ClassDeclaration(_)
            | Statement::ExportDeclaration(_) => Ok(()), // defined in passes 1–2
            Statement::BlockStatement(block) => {
                self.push_scope();
                for s in block.body.iter() {
                    self.compile_statement(s)?;
                    if !self.needs_terminator() {
                        break;
                    }
                }
                // Normal block exit disposes block-scope resources.
                if self.needs_terminator() {
                    let depth = self.scopes.len() - 1;
                    self.dispose_to(depth)?;
                }
                self.pop_scope();
                Ok(())
            }
            Statement::ExpressionStatement(es) => {
                self.compile_expression(&es.expression)?;
                Ok(())
            }
            Statement::ReturnStatement(rs) => {
                // Async functions return resolved promises, never f64.
                if self.async_cx == Some(true) {
                    let v = match &rs.argument {
                        Some(e) => {
                            let compiled = self.compile_expression(e)?;
                            expect_num(compiled, "return")?
                        }
                        None => self.const_f64(0.0),
                    };
                    match crate::codegen::promise::new_resolved(self, v)? {
                        Val::Obj { ptr, .. } => {
                            self.builder
                                .build_return(Some(&ptr))
                                .map_err(|e| anyhow!("return: {e:?}"))?;
                        }
                        _ => unreachable!("new_resolved returns objects"),
                    }
                    return Ok(());
                }
                // Inside generators, `return v` finishes the sequence
                // (`{ value: v, done: true }` semantics).
                if let Some(st) = self.state_mode.clone() {
                    let v = match &rs.argument {
                        Some(e) => {
                            let compiled = self.compile_expression(e)?;
                            expect_num(compiled, "return")?
                        }
                        None => self.const_f64(0.0),
                    };
                    let i64t = self.context.i64_type();
                    let value_p = crate::codegen::generator::state_field_ptr(
                        self, st.struct_ty, st.state, 2, "gen.value.p",
                    )?;
                    self.builder
                        .build_store(value_p, v)
                        .map_err(|e| anyhow!("value store: {e:?}"))?;
                    let done_p = crate::codegen::generator::state_field_ptr(
                        self, st.struct_ty, st.state, 1, "gen.done.p",
                    )?;
                    self.builder
                        .build_store(done_p, i64t.const_int(1, false))
                        .map_err(|e| anyhow!("done store: {e:?}"))?;
                    let zero = self.const_f64(0.0);
                    self.builder
                        .build_return(Some(&zero))
                        .map_err(|e| anyhow!("return: {e:?}"))?;
                    return Ok(());
                }
                // Plain functions return the inferred kind (checked below);
                // `return f(args)` in tail position emits a `tail` call.
                // Outside functions (methods, generators, main) keeps the
                // legacy numeric return (separate machineries, unchanged).
                if self.current_qual.is_none() {
                    let v = match &rs.argument {
                        Some(e) => {
                            let compiled = self.compile_expression(e)?;
                            expect_num(compiled, "return")?
                        }
                        None => self.const_f64(0.0),
                    };
                    self.dispose_to(0)?;
                    self.builder
                        .build_return(Some(&v))
                        .map_err(|e| anyhow!("return: {e:?}"))?;
                    return Ok(());
                }
                if let Some(e) = &rs.argument {
                    if let Expression::CallExpression(ce) = e {
                        if let Expression::Identifier(id) = &ce.callee {
                            let name = id.name.as_str().to_string();
                            // A Func-typed binding (local, param, capture)
                            // wins over any global of the same name.
                            let is_local_func = self
                                .boxes
                                .contains_key(&name)
                                || matches!(
                                    self.vars.get(&name),
                                    Some(s) if s.kind == ValKind::Func
                                );
                            if is_local_func {
                                return self.return_tail_call(&name, ce, true);
                            }
                            if let Some(_q) = self.resolve_fn(&name) {
                                // Only plain calls tail-convert (generators
                                // build state, async wraps promises).
                                if !self.generators.contains(&name)
                                    && !self.async_fns.contains(&name)
                                {
                                    return self.return_tail_call(&name, ce, false);
                                }
                            }
                        }
                    }
                }
                let qual = self.current_qual.clone().ok_or_else(|| {
                    anyhow!("return outside a function (compiler bug)")
                })?;
                let expected = self
                    .func_ret_kind
                    .get(&qual)
                    .copied()
                    .unwrap_or(ValKind::Num);
                let ret: BasicValueEnum<'ctx> = match &rs.argument {
                    Some(e) => {
                        let compiled = self.compile_expression(e)?;
                        self.check_return_kind(&qual, expected, compiled)?
                    }
                    None => match expected {
                        ValKind::Num => self.const_f64(0.0).as_basic_value_enum(),
                        _ => self.null_ptr().as_basic_value_enum(),
                    },
                };
                // `return` abandons every scope: dispose everything live.
                self.dispose_to(0)?;
                self.builder
                    .build_return(Some(&ret))
                    .map_err(|e| anyhow!("return: {e:?}"))?;
                Ok(())
            }
            Statement::IfStatement(is) => self.compile_if(is),
            Statement::WhileStatement(ws) => self.compile_while(ws),
            Statement::DoWhileStatement(dw) => self.compile_do_while(dw),
            Statement::SwitchStatement(sw) => self.compile_switch(sw),
            Statement::ForStatement(fs) => self.compile_for(fs),
            Statement::ForOfStatement(fs) => self.compile_for_of(fs),
            Statement::ForInStatement(fi) => self.compile_for_in(fi),
            Statement::BreakStatement(_) | Statement::ContinueStatement(_) => {
                anyhow::bail!("break/continue only inside for/while")
            }
            Statement::TryStatement(_)
            | Statement::ThrowStatement(_)
            | Statement::LabeledStatement(_)
            | Statement::WithStatement(_) => {
                anyhow::bail!("unsupported statement in V0: {}", stmt_name(stmt))
            }
            _ if is_erasable(stmt) => Ok(()),
            _ => anyhow::bail!("unsupported statement in V0: {}", stmt_name(stmt)),
        }
    }

    /// Check a `return` value against the declared kind (shape-verified
    /// for objects) and lower it to the return payload.
    pub(crate) fn check_return_kind(
        &mut self,
        qual: &str,
        expected: ValKind,
        v: Val<'ctx>,
    ) -> Result<BasicValueEnum<'ctx>> {
        match (v, expected) {
            (Val::Num(f), ValKind::Num) => Ok(f.as_basic_value_enum()),
            (Val::Str(p), ValKind::Str) => Ok(p.as_basic_value_enum()),
            (Val::Arr(p), ValKind::Arr) => Ok(p.as_basic_value_enum()),
            (Val::Func(p), ValKind::Func) => Ok(p.as_basic_value_enum()),
            (Val::Obj { ptr, shape }, ValKind::Obj) => {
                match self.func_ret_obj.get(qual).cloned() {
                    Some(RetObj::Literal(key)) => {
                        let actual = self.shape_to_key(shape);
                        if actual != key {
                            anyhow::bail!(
                                "return layout mismatch in `{qual}` (got {{{}}}, declared {{{}}})",
                                key_summary(&actual),
                                key_summary(&key),
                            );
                        }
                    }
                    Some(RetObj::Class(want)) => {
                        let actual = self.shapes[shape as usize].class.clone();
                        if actual.as_deref() != Some(want.as_str()) {
                            anyhow::bail!(
                                "return class mismatch in `{qual}` (got {}, declared `{want}`)",
                                actual.as_deref().unwrap_or("object literal"),
                            );
                        }
                    }
                    None => anyhow::bail!(
                        "return of object in `{qual}` has no tracked layout (compiler bug)"
                    ),
                }
                Ok(ptr.as_basic_value_enum())
            }
            (v, k) => anyhow::bail!(
                "return kind mismatch in `{qual}` (got {}, declared {})",
                kind_name(kind_of_val(&v)),
                kind_name(k),
            ),
        }
    }

    /// `return f(args)` in tail position: dispose scopes, emit a `tail`
    /// call, and return its value. Self-recursion with matching arity
    /// becomes a loop under LLVM optimization (no stack growth).
    /// Indirect (`return g(args)` with `g` a closure binding) fans out
    /// per-target `tail` calls behind the same switch jump-table.
    pub(crate) fn return_tail_call(
        &mut self,
        name: &str,
        ce: &CallExpression<'_>,
        is_local: bool,
    ) -> Result<()> {
        // The tail value must match the caller's declared return kind.
        let caller = self.current_qual.clone().ok_or_else(|| {
            anyhow!("return outside a function (compiler bug)")
        })?;
        let caller_ret = self
            .func_ret_kind
            .get(&caller)
            .copied()
            .unwrap_or(ValKind::Num);
        // Async/generator tails stay plain (promise/state machinery).
        if self.async_cx == Some(true) || self.state_mode.is_some() {
            let v = if is_local {
                self.compile_indirect_call(name, ce)?
            } else {
                self.compile_direct_call(name, ce)?
            };
            let ret = self.check_return_kind(&caller, caller_ret, v)?;
            self.dispose_to(0)?;
            self.builder
                .build_return(Some(&ret))
                .map_err(|e| anyhow!("return: {e:?}"))?;
            return Ok(());
        }
        // Materialize call-site values first (caller-side effects), then
        // dispose (callee frame reuses ours — nothing live may survive).
        let mut vals: Vec<Val<'ctx>> = Vec::new();
        for a in ce.arguments.iter() {
            let e = crate::codegen::argument_to_expression(a)?;
            vals.push(self.compile_expression(e)?);
        }
        let arg_kinds: Vec<ValKind> =
            vals.iter().map(crate::codegen::kind_of_val).collect();
        self.dispose_to(0)?;
        if !is_local {
            let qual = self.resolve_fn(name).ok_or_else(|| {
                anyhow!("call to undefined function `{name}`")
            })?;
            if self.generators.contains(&qual) || self.async_fns.contains(&qual) {
                anyhow::bail!("async/generator calls are not tail-convertible (use plain `return f(…)` value form)");
            }
            // Kind + arity checks mirror the direct path.
            let arity = self.func_arity.get(&qual).copied().unwrap_or(0) as usize;
            if vals.len() != arity {
                anyhow::bail!(
                    "arity mismatch tail-calling `{name}`: expected {arity}, got {}",
                    vals.len()
                );
            }
            let kinds = self
                .func_param_kinds
                .get(&qual)
                .cloned()
                .unwrap_or_else(|| vec![ValKind::Num; arity]);
            // Tail result must match the caller's return kind.
            let callee_ret = self.func_ret_kind.get(&qual).copied().unwrap_or(ValKind::Num);
            if callee_ret != caller_ret {
                anyhow::bail!(
                    "tail call `{name}(…)` returns {} but `{caller}` declares {} (convert or wrap it)",
                    crate::codegen::kind_name(callee_ret),
                    crate::codegen::kind_name(caller_ret),
                );
            }
            if callee_ret == ValKind::Obj {
                let want = self.func_ret_obj.get(&caller).cloned();
                let got = self.func_ret_obj.get(&qual).cloned();
                if want != got {
                    anyhow::bail!(
                        "tail call `{name}(…)` returns a different object layout than `{caller}` declares"
                    );
                }
            }
            let fv = *self
                .functions
                .get(&qual)
                .ok_or_else(|| anyhow!("function `{qual}` vanished (compiler bug)"))?;
            let mut args = self.coerce_args_for(&qual, vals, &kinds)?;
            args.push(self.direct_call_env(&qual)?.into());
            let call = self
                .builder
                .build_call(fv, &args, "tail.call")
                .map_err(|e| anyhow!("tail call {name}: {e:?}"))?;
            call.set_tail_call(true);
            let ret = self.call_result(&qual, name, call)?;
            let ret = self.check_return_kind(&caller, caller_ret, ret)?;
            self.builder
                .build_return(Some(&ret))
                .map_err(|e| anyhow!("tail ret: {e:?}"))?;
            self.prune_notes
                .push(format!("tail call `return {name}(…)` (frame reused)"));
            return Ok(());
        }
        // Indirect tail: open the closure, switch per target, each case
        // `tail call`s and returns directly (no merge — true tail).
        let closure = if let Some(b) = self.boxes.get(name).copied() {
            match self.load_boxed(name, b)? {
                Val::Func(p) => p,
                _ => anyhow::bail!("`{name}` is not a function"),
            }
        } else {
            let slot = *self
                .vars
                .get(name)
                .ok_or_else(|| anyhow!("`{name}` vanished (compiler bug)"))?;
            match self.load_var(name, slot)? {
                Val::Func(p) => p,
                _ => anyhow::bail!("`{name}` is not a function"),
            }
        };
        let (id64, env) = self.open_closure(closure)?;
        let (targets, ret0, _shape) = self.indirect_plan(name, &vals, &arg_kinds)?;
        // Tail results must match the caller's declared kind.
        if ret0 != caller_ret {
            anyhow::bail!(
                "indirect tail call `{name}(…)` returns {} but `{caller}` declares {}",
                crate::codegen::kind_name(ret0),
                crate::codegen::kind_name(caller_ret),
            );
        }
        let kinds = self
            .func_param_kinds
            .get(&targets[0])
            .cloned()
            .unwrap_or_default();
        let target0 = targets[0].clone();
        let mut args = self.coerce_args_for(&target0, vals, &kinds)?;
        args.push(env.into());
        let parent = self.current_fn()?;
        let i64t = self.context.i64_type();
        let trap_bb = self.context.append_basic_block(parent, "tail.trap");
        let mut case_blocks = Vec::with_capacity(targets.len());
        for _ in &targets {
            case_blocks.push(self.context.append_basic_block(parent, "tail.case"));
        }
        let ids: Vec<u64> = targets
            .iter()
            .map(|t| *self.func_ids.get(t).expect("target id") as u64)
            .collect();
        let cases: Vec<(inkwell::values::IntValue<'ctx>, inkwell::basic_block::BasicBlock<'ctx>)> =
            ids.into_iter()
                .map(|id| i64t.const_int(id, false))
                .zip(case_blocks.iter().copied())
                .collect();
        self.builder
            .build_switch(id64, trap_bb, &cases)
            .map_err(|e| anyhow!("tail switch: {e:?}"))?;
        self.builder.position_at_end(trap_bb);
        let trap = self
            .module
            .get_function("llvm.trap")
            .ok_or_else(|| anyhow!("llvm.trap missing (compiler bug)"))?;
        self.builder
            .build_call(trap, &[], "tail.bad")
            .map_err(|e| anyhow!("trap: {e:?}"))?;
        self.builder
            .build_unreachable()
            .map_err(|e| anyhow!("unreachable: {e:?}"))?;
        for (tname, bb) in targets.iter().zip(case_blocks.iter()) {
            self.builder.position_at_end(*bb);
            let fv = *self
                .functions
                .get(tname)
                .ok_or_else(|| anyhow!("function `{tname}` vanished (compiler bug)"))?;
            let call = self
                .builder
                .build_call(fv, &args, "tail.icall")
                .map_err(|e| anyhow!("tail call {tname}: {e:?}"))?;
            call.set_tail_call(true);
            let v = self.call_result(tname, tname, call)?;
            let ret = self.check_return_kind(&caller, caller_ret, v)?;
            self.builder
                .build_return(Some(&ret))
                .map_err(|e| anyhow!("tail ret: {e:?}"))?;
        }
        self.prune_notes
            .push(format!("tail call `return {name}(…)` (indirect, frame reused)"));
        Ok(())
    }


    pub(crate) fn compile_var_decl(&mut self, decl: &VariableDeclaration<'_>) -> Result<()> {
        use oxc_ast::ast::VariableDeclarationKind as Kind;
        // Top-level bindings join the bundle-wide claim set so
        // cross-module collisions are loud, not silent.
        let top_level = self.scopes.len() == 1;
        let is_using = matches!(decl.kind, Kind::Using);
        if matches!(decl.kind, Kind::AwaitUsing) {
            anyhow::bail!("`await using` needs async support (planned after imports)");
        }
        for d in decl.declarations.iter() {
            let name = binding_name(&d.id);
            if name == "<destructuring-unsupported>" {
                anyhow::bail!("destructuring not supported in V0");
            }
            if is_using && d.init.is_none() {
                anyhow::bail!("`using {name}` requires an initializer");
            }
            if is_using && self.state_mode.is_some() {
                anyhow::bail!("`using` inside generators planned (dispose must survive yields)");
            }
            if top_level {
                self.claim(&name)?;
            }
            let annotated = d
                .type_annotation
                .as_ref()
                .map_or(LangType::Unknown, |a| from_ts_annotation(&a.type_annotation));
            // Box-bound locals always heap-allocate (cells outlive frames
            // through closures); autofree only applies to pure stack locals.
            let is_boxed = self.boxed_names.contains(&name);
            let stack = !self.escaped.contains(&name) && !is_boxed;
            // Self-recursive closures (`let f = () => f()`) pre-create the
            // Func slot so the body resolves the outer name; the closure
            // value itself is stored after lowering (calls happen later).
            let pre_slot = if !is_boxed
                && matches!(
                    &d.init,
                    Some(
                        Expression::ArrowFunctionExpression(_)
                            | Expression::FunctionExpression(_)
                    )
                ) {
                let slot = self.alloca_ptr_entry(&name)?;
                self.builder
                    .build_store(slot, self.null_ptr())
                    .map_err(|e| anyhow!("store {name}: {e:?}"))?;
                self.declare_var(
                    name.clone(),
                    Self::ref_slot(slot, ValKind::Func, None),
                );
                Some(slot)
            } else {
                None
            };
            let init_v: Val = match &d.init {
                Some(e) => self.with_stack_hint(stack, |g| g.compile_expression(e))?,
                None => match annotated {
                    // `let a: number[];` has no addressable value — require
                    // an initializer instead of inventing a null array.
                    LangType::NumberArray => {
                        anyhow::bail!("number[] `{name}` requires an initializer in V0")
                    }
                    _ => Val::Num(self.const_f64(0.0)),
                },
            };
            let kind = match (&init_v, annotated) {
                (Val::Func(_), _) => ValKind::Func,
                (Val::Str(_), LangType::Str) | (Val::Str(_), LangType::Unknown) => ValKind::Str,
                (Val::Str(_), _) => {
                    anyhow::bail!("cannot initialize `{name}` of non-string type with a string")
                }
                (Val::Arr(_), LangType::NumberArray)
                | (Val::Arr(_), LangType::Unknown) => ValKind::Arr,
                (Val::Arr(_), _) => {
                    anyhow::bail!("cannot initialize `{name}` of non-array type with an array")
                }
                (Val::Obj { .. }, _) => ValKind::Obj,
                (Val::Num(_), LangType::NumberArray) => {
                    anyhow::bail!("cannot initialize number[] `{name}` with a number")
                }
                (Val::Num(_), _) => ValKind::Num,
            };
            // Inferred `number[]` / `string` for unannotated literals.
            let declared = match (annotated, kind) {
                (LangType::Unknown, ValKind::Arr) => LangType::NumberArray,
                (LangType::Unknown, ValKind::Str) => LangType::Str,
                _ => annotated,
            };
            let hint: Option<NumericHint> = match &d.init {
                Some(Expression::NumericLiteral(n)) => Some(infer_numeric_literal(n.value)),
                _ => None,
            };
            self.type_notes.push(TypeNote::new(&name, declared, hint));

            // Box-bound locals (captured below): cells outlive frames, so
            // values never stack-promote. In functions the cell was hoisted
            // at entry (envs snapshot it); at main level or inside loop
            // bodies the cell allocates on first touch (per-iteration
            // freshness comes from refreshes, not hoisting).
            if is_boxed {
                let in_function = self.current_qual.is_some();
                let binding = match self.boxes.get(&name).copied() {
                    Some(b) => {
                        if self.loop_depth > 0 {
                            // Fresh per-iteration cell (shares the slot).
                            self.refresh_box(&name, false)?;
                            *self.boxes.get(&name).ok_or_else(|| {
                                anyhow!("captured `{name}` has no box (compiler bug)")
                            })?
                        } else {
                            b
                        }
                    }
                    None => {
                        if in_function && self.loop_depth == 0 {
                            anyhow::bail!(
                                "captured `{name}` has no box (compiler bug)"
                            )
                        }
                        // Main level (no entry phase): allocate on demand.
                        let (kind2, shape2) = match &init_v {
                            Val::Num(_) => (ValKind::Num, None),
                            Val::Str(_) => (ValKind::Str, None),
                            Val::Arr(_) => (ValKind::Arr, None),
                            Val::Func(_) => (ValKind::Func, None),
                            Val::Obj { shape, .. } => (ValKind::Obj, Some(*shape)),
                        };
                        if kind2 != kind {
                            anyhow::bail!(
                                "kind change rebinding captured `{name}` (monomorphic captures)"
                            );
                        }
                        let slot = self.alloc_box(&name)?;
                        self.boxes.insert(
                            name.clone(),
                            BoxBinding { slot, kind: kind2, shape: shape2 },
                        );
                        BoxBinding { slot, kind: kind2, shape: shape2 }
                    }
                };
                if kind != binding.kind {
                    anyhow::bail!(
                        "kind change rebinding captured `{name}` (monomorphic captures)"
                    );
                }
                self.store_boxed(&name, binding, init_v)?;
                self.vars.remove(&name);
                if matches!(init_v, Val::Func(_)) {
                    if let Some(init) = &d.init {
                        self.track_fn_set(&name, init);
                    }
                }
                continue;
            }

            // Generator-state mode: locals live in state-struct fields.
            if let Some(st) = self.state_mode.clone() {
                let idx = *st.layout.index.get(&name).ok_or_else(|| {
                    anyhow!("`{name}` missing from generator state (compiler bug)")
                })?;
                let fty = st.layout.fields[idx as usize].1;
                let fp = crate::codegen::generator::state_field_ptr(
                    self, st.struct_ty, st.state, 3 + idx, "gen.local",
                )?;
                let init_kind = match &init_v {
                    Val::Num(_) => ValKind::Num,
                    Val::Arr(_) => ValKind::Arr,
                    Val::Obj { .. } => ValKind::Obj,
                    Val::Str(_) => ValKind::Str,
                    Val::Func(_) => ValKind::Func,
                };
                if init_kind != fty {
                    anyhow::bail!("kind mismatch for generator local `{name}`");
                }
                match init_v {
                    Val::Num(f) => {
                        self.builder
                            .build_store(fp, f)
                            .map_err(|e| anyhow!("store {name}: {e:?}"))?;
                        self.declare_var(name, Self::num_slot(fp));
                    }
                    Val::Func(p) => {
                        self.builder
                            .build_store(fp, p)
                            .map_err(|e| anyhow!("store {name}: {e:?}"))?;
                        self.declare_var(
                            name,
                            Self::ref_slot(fp, ValKind::Func, None),
                        );
                    }
                    Val::Arr(p) => {
                        self.builder
                            .build_store(fp, p)
                            .map_err(|e| anyhow!("store {name}: {e:?}"))?;
                        self.declare_var(
                            name,
                            Self::ref_slot(fp, ValKind::Arr, None),
                        );
                    }
                    Val::Str(p) => {
                        self.builder
                            .build_store(fp, p)
                            .map_err(|e| anyhow!("store {name}: {e:?}"))?;
                        self.declare_var(
                            name,
                            Self::ref_slot(fp, ValKind::Str, None),
                        );
                    }
                    Val::Obj { .. } => {
                        anyhow::bail!("object locals unsupported in generators");
                    }
                }
                continue;
            }

            match init_v {
                Val::Num(f) => {
                    if is_using {
                        anyhow::bail!("`using {name}` needs an object with dispose() (got number)");
                    }
                    let alloca = self.alloca_entry(&name)?;
                    self.builder
                        .build_store(alloca, f)
                        .map_err(|e| anyhow!("store {name}: {e:?}"))?;
                    // Shadowing: a fresh local hides any ancestor box.
                    self.boxes.remove(&name);
                    self.declare_var(name, Self::num_slot(alloca));
                }
                Val::Func(f) => {
                    if is_using {
                        anyhow::bail!("`using {name}` needs an object with dispose() (got function)");
                    }
                    // Self-recursive inits reuse the pre-created slot.
                    let alloca = match pre_slot {
                        Some(s) => s,
                        None => self.alloca_ptr_entry(&name)?,
                    };
                    self.builder
                        .build_store(alloca, f)
                        .map_err(|e| anyhow!("store {name}: {e:?}"))?;
                    self.declare_var(name.clone(), Self::ref_slot(alloca, ValKind::Func, None));
                    if let Some(init) = &d.init {
                        self.track_fn_set(&name, init);
                    }
                }
                Val::Arr(p) => {
                    if is_using {
                        anyhow::bail!("`using {name}` needs an object with dispose() (got number[])");
                    }
                    let alloca = self.alloca_ptr_entry(&name)?;
                    self.builder
                        .build_store(alloca, p)
                        .map_err(|e| anyhow!("store {name}: {e:?}"))?;
                    self.declare_var(name, Self::ref_slot(alloca, ValKind::Arr, None));
                }
                Val::Str(p) => {
                    if is_using {
                        anyhow::bail!("`using {name}` needs an object with dispose() (got string)");
                    }
                    let alloca = self.alloca_ptr_entry(&name)?;
                    self.builder
                        .build_store(alloca, p)
                        .map_err(|e| anyhow!("store {name}: {e:?}"))?;
                    self.declare_var(name, Self::ref_slot(alloca, ValKind::Str, None));
                }
                Val::Obj { ptr: p, shape } => {
                    let alloca = self.alloca_ptr_entry(&name)?;
                    self.builder
                        .build_store(alloca, p)
                        .map_err(|e| anyhow!("store {name}: {e:?}"))?;
                    self.declare_var(
                        name.clone(),
                        Self::ref_slot(alloca, ValKind::Obj, Some(shape)),
                    );
                    if is_using {
                        self.register_using(&name, shape)?;
                    }
                }
            }
        }
        Ok(())
    }

    pub(crate) fn compile_if(&mut self, is: &IfStatement<'_>) -> Result<()> {
        let parent = self.current_fn()?;
        let cond = self.truthy(&is.test, "ifcond")?;
        let then_bb = self.context.append_basic_block(parent, "then");
        let else_bb = self.context.append_basic_block(parent, "else");
        let merge_bb = self.context.append_basic_block(parent, "ifmerge");
        self.builder
            .build_conditional_branch(cond, then_bb, else_bb)
            .map_err(|e| anyhow!("if branch: {e:?}"))?;

        self.builder.position_at_end(then_bb);
        self.push_scope();
        self.compile_statement(&is.consequent)?;
        self.pop_scope();
        if self.needs_terminator() {
            self.builder
                .build_unconditional_branch(merge_bb)
                .map_err(|e| anyhow!("then→merge: {e:?}"))?;
        }

        self.builder.position_at_end(else_bb);
        if let Some(alt) = &is.alternate {
            self.push_scope();
            self.compile_statement(alt)?;
            self.pop_scope();
        }
        if self.needs_terminator() {
            self.builder
                .build_unconditional_branch(merge_bb)
                .map_err(|e| anyhow!("else→merge: {e:?}"))?;
        }

        self.builder.position_at_end(merge_bb);
        Ok(())
    }

    pub(crate) fn compile_while(&mut self, ws: &WhileStatement<'_>) -> Result<()> {
        let parent = self.current_fn()?;
        let cond_bb = self.context.append_basic_block(parent, "while.cond");
        let body_bb = self.context.append_basic_block(parent, "while.body");
        let end_bb = self.context.append_basic_block(parent, "while.end");

        self.builder
            .build_unconditional_branch(cond_bb)
            .map_err(|e| anyhow!("while entry: {e:?}"))?;
        self.builder.position_at_end(cond_bb);
        let cond = self.truthy(&ws.test, "whilecond")?;
        self.builder
            .build_conditional_branch(cond, body_bb, end_bb)
            .map_err(|e| anyhow!("while branch: {e:?}"))?;

        self.builder.position_at_end(body_bb);
        let outer = self.scopes.len();
        self.push_scope();
        let body_d = self.scopes.len();
        self.cont_stack.push((cond_bb, body_d));
        let r = self.compile_loop_body(&ws.body, end_bb, outer);
        self.cont_stack.pop();
        if r.is_ok() && self.needs_terminator() {
            // Normal iteration end disposes iteration-scope resources.
            self.dispose_to(body_d - 1)?;
        }
        self.pop_scope();
        r?;
        if self.needs_terminator() {
            self.builder
                .build_unconditional_branch(cond_bb)
                .map_err(|e| anyhow!("while backedge: {e:?}"))?;
        }

        self.builder.position_at_end(end_bb);
        Ok(())
    }

    pub(crate) fn compile_for(&mut self, fs: &ForStatement<'_>) -> Result<()> {
        let parent = self.current_fn()?;
        let outer = self.scopes.len();
        self.push_scope();

        // Boxed init bindings (`for (let i = …)` captured below) refresh
        // per iteration with value carry-over (spec CreatePerIteration).
        let mut iter_boxes: Vec<String> = Vec::new();
        if let Some(init) = &fs.init {
            if let ForStatementInit::VariableDeclaration(decl) = init {
                self.compile_var_decl(decl)?;
                for d in decl.declarations.iter() {
                    let bn = binding_name(&d.id);
                    if self.boxed_names.contains(&bn) {
                        iter_boxes.push(bn);
                    }
                }
            } else if let Some(e) = init.as_expression() {
                self.compile_expression(e)?;
            }
        }

        let cond_bb = self.context.append_basic_block(parent, "for.cond");
        let body_bb = self.context.append_basic_block(parent, "for.body");
        let latch_bb = self.context.append_basic_block(parent, "for.latch");
        let end_bb = self.context.append_basic_block(parent, "for.end");

        self.builder
            .build_unconditional_branch(cond_bb)
            .map_err(|e| anyhow!("for entry: {e:?}"))?;

        self.builder.position_at_end(cond_bb);
        if let Some(test) = &fs.test {
            let cond = self.truthy(test, "forcond")?;
            self.builder
                .build_conditional_branch(cond, body_bb, end_bb)
                .map_err(|e| anyhow!("for branch: {e:?}"))?;
        } else {
            self.builder
                .build_unconditional_branch(body_bb)
                .map_err(|e| anyhow!("for branch: {e:?}"))?;
        }

        self.builder.position_at_end(body_bb);
        // Per-iteration cells for captured init bindings (copy carry-over).
        for bn in iter_boxes.iter() {
            self.refresh_box(bn, true)?;
        }
        self.push_scope();
        let body_d = self.scopes.len();
        self.cont_stack.push((latch_bb, body_d));
        let r = self.compile_loop_body(&fs.body, end_bb, outer);
        self.cont_stack.pop();
        if r.is_ok() && self.needs_terminator() {
            self.dispose_to(body_d - 1)?;
        }
        self.pop_scope();
        if r.is_err() {
            self.pop_scope();
            return r;
        }
        if self.needs_terminator() {
            self.builder
                .build_unconditional_branch(latch_bb)
                .map_err(|e| anyhow!("for body→latch: {e:?}"))?;
        }

        self.builder.position_at_end(latch_bb);
        if let Some(update) = &fs.update {
            self.compile_expression(update)?;
        }
        self.builder
            .build_unconditional_branch(cond_bb)
            .map_err(|e| anyhow!("for latch: {e:?}"))?;

        self.builder.position_at_end(end_bb);
        // Loop exit disposes init-scope resources too.
        if self.needs_terminator() {
            self.dispose_to(outer)?;
        }
        self.pop_scope();
        Ok(())
    }

    /// Body compiler with `break` → `break_bb`, `continue` → `cont_bb`.
    /// `outer` = scope depth the loop abandons on `break`;
    /// `body_d` = body scope depth (`continue`/iteration-end keeps
    /// anything at or below `body_d - 1`, i.e. init bindings survive).
    pub(crate) fn compile_loop_body(
        &mut self,
        stmt: &Statement<'_>,
        break_bb: inkwell::basic_block::BasicBlock<'ctx>,
        outer: usize,
    ) -> Result<()> {
        // Loop-body depth for per-iteration boxes (`let`s declared while
        // >0 get fresh cells per execution). Also counts switch bodies —
        // harmless (only zero vs non-zero matters).
        self.loop_depth += 1;
        let r = self.compile_loop_body_inner(stmt, break_bb, outer);
        self.loop_depth -= 1;
        r
    }

    fn compile_loop_body_inner(
        &mut self,
        stmt: &Statement<'_>,
        break_bb: inkwell::basic_block::BasicBlock<'ctx>,
        outer: usize,
    ) -> Result<()> {
        match stmt {
            Statement::BreakStatement(_) => {
                self.dispose_to(outer)?;
                self.builder
                    .build_unconditional_branch(break_bb)
                    .map_err(|e| anyhow!("break: {e:?}"))?;
                Ok(())
            }
            Statement::ContinueStatement(_) => {
                // Innermost enclosing loop (switches are transparent).
                let (cont, cbody_d) = self
                    .cont_stack
                    .last()
                    .copied()
                    .ok_or_else(|| anyhow!("continue outside a loop"))?;
                self.dispose_to(cbody_d - 1)?;
                self.builder
                    .build_unconditional_branch(cont)
                    .map_err(|e| anyhow!("continue: {e:?}"))?;
                Ok(())
            }
            Statement::BlockStatement(block) => {
                for s in block.body.iter() {
                    self.compile_loop_body(s, break_bb, outer)?;
                    if !self.needs_terminator() {
                        break;
                    }
                }
                Ok(())
            }
            Statement::IfStatement(is) => {
                let parent = self.current_fn()?;
                let cond = self.truthy(&is.test, "ifcond")?;
                let then_bb = self.context.append_basic_block(parent, "then");
                let else_bb = self.context.append_basic_block(parent, "else");
                let merge_bb = self.context.append_basic_block(parent, "ifmerge");
                self.builder
                    .build_conditional_branch(cond, then_bb, else_bb)
                    .map_err(|e| anyhow!("if br: {e:?}"))?;
                self.builder.position_at_end(then_bb);
                self.compile_loop_body(&is.consequent, break_bb, outer)?;
                if self.needs_terminator() {
                    self.builder
                        .build_unconditional_branch(merge_bb)
                        .map_err(|e| anyhow!("then merge: {e:?}"))?;
                }
                self.builder.position_at_end(else_bb);
                if let Some(alt) = &is.alternate {
                    self.compile_loop_body(alt, break_bb, outer)?;
                }
                if self.needs_terminator() {
                    self.builder
                        .build_unconditional_branch(merge_bb)
                        .map_err(|e| anyhow!("else merge: {e:?}"))?;
                }
                self.builder.position_at_end(merge_bb);
                Ok(())
            }
            other => self.compile_statement(other),
        }
    }

    /// `for (let x of arr)` / `for (x of set)` / `for ([k,v] of map)`.
    /// Desugared to an indexed loop over the backing store (length is
    /// reloaded every iteration, matching live-length spec behavior).
    /// `for await` needs async runtimes — clear error, not silent.
    pub(crate) fn compile_for_of(&mut self, fs: &ForOfStatement<'_>) -> Result<()> {
        if fs.r#await {
            anyhow::bail!("for await needs async support (planned after imports)");
        }
        // Evaluate the iterable once.
        let src_kind: ValKind;
        let items: PointerValue<'ctx>;
        let vals: Option<PointerValue<'ctx>>;
        match self.compile_expression(&fs.right)? {
            Val::Num(_) | Val::Func(_) => anyhow::bail!("for-of needs an iterable (number[]/Set/Map)"),
            Val::Arr(p) => {
                src_kind = ValKind::Num;
                items = p;
                vals = None;
            }
            Val::Obj { ptr, shape } => {
                let class = self.shapes[shape as usize].class.clone();
                match class.as_deref() {
                    Some("Set") => {
                        src_kind = ValKind::Num;
                        items = crate::codegen::collections::set_items(self, ptr, shape)?;
                        vals = None;
                    }
                    Some("Map") => {
                        src_kind = ValKind::Arr;
                        let (k, v) =
                            crate::codegen::collections::map_arrays(self, ptr, shape)?;
                        items = k;
                        vals = Some(v);
                    }
                    Some(c) if c.starts_with("Generator$") => {
                        // Generator iteration: per step, next() → done?
                        // exit : value. Implemented inline (no desugar).
                        return self.compile_for_of_generator(fs, ptr, c);
                    }
                    _ => anyhow::bail!("for-of needs an iterable (number[]/Set/Map/generator)"),
                }
            }
            Val::Str(base) => {
                // Strings iterate UTF-8 code points (spec); dedicated path.
                return self.compile_for_of_str(fs, base);
            }
        }

        // Loop variable: fresh `let` or existing assignment target.
        let outer = self.scopes.len();
        self.push_scope();
        let (varname, varkind, varslot) = match &fs.left {
            ForStatementLeft::VariableDeclaration(decl) => {
                if decl.declarations.len() != 1 {
                    anyhow::bail!("for-of takes exactly one binding");
                }
                let d = &decl.declarations[0];
                let name = binding_name(&d.id);
                if name == "<destructuring-unsupported>" {
                    anyhow::bail!("destructuring in for-of needs binding patterns (planned)");
                }
                if d.init.is_some() {
                    anyhow::bail!("for-of binding takes no initializer");
                }
                // Boxed bindings (captured below): a box slot outside the
                // loop plus an initial cell (envs never observe null);
                // per-iteration refresh happens in the body.
                if self.boxed_names.contains(&name) {
                    let slot = self.alloc_box(&name)?;
                    self.boxes.insert(
                        name.clone(),
                        BoxBinding { slot, kind: src_kind, shape: None },
                    );
                    self.escaped.insert(name.clone());
                    self.scope_push_name(name.clone());
                    (name, src_kind, Self::ref_slot(slot, src_kind, None))
                } else {
                    let slot = match src_kind {
                        ValKind::Num => {
                            let a = self.alloca_entry(&name)?;
                            Self::num_slot(a)
                        }
                        ValKind::Arr => {
                            let a = self.alloca_ptr_entry(&name)?;
                            Self::ref_slot(a, ValKind::Arr, None)
                        }
                        ValKind::Str => {
                            let a = self.alloca_ptr_entry(&name)?;
                            Self::ref_slot(a, ValKind::Str, None)
                        }
                        ValKind::Obj | ValKind::Func => {
                            anyhow::bail!("for-of yields numbers or [k,v] pairs only")
                        }
                    };
                    self.declare_var(name.clone(), slot);
                    (name, src_kind, slot)
                }
            }
            _ => match fs.left.as_assignment_target() {
                Some(AssignmentTarget::AssignmentTargetIdentifier(id)) => {
                    let name = id.name.as_str().to_string();
                    // Captured boxes store through the cell (shared, no
                    // refresh — plain targets are not new bindings).
                    if let Some(b) = self.boxes.get(&name).copied() {
                        if b.kind != src_kind {
                            anyhow::bail!("for-of kind mismatch for `{name}`");
                        }
                        (name, src_kind, Self::ref_slot(b.slot, src_kind, b.shape))
                    } else {
                        let slot = *self
                            .vars
                            .get(&name)
                            .ok_or_else(|| anyhow!("for-of over undefined variable `{name}`"))?;
                        if slot.kind != src_kind {
                            anyhow::bail!("for-of kind mismatch for `{name}`");
                        }
                        (name, slot.kind, slot)
                    }
                }
                _ => anyhow::bail!("for-of needs `let x` or a plain variable"),
            },
        };

        let parent = self.current_fn()?;
        let i64t = self.context.i64_type();
        let idx_ptr = self.alloca_entry("forof.idx")?;
        self.builder
            .build_store(idx_ptr, i64t.const_zero())
            .map_err(|e| anyhow!("for-of store: {e:?}"))?;

        let header = self.context.append_basic_block(parent, "forof.cond");
        let body_bb = self.context.append_basic_block(parent, "forof.body");
        let latch = self.context.append_basic_block(parent, "forof.latch");
        let end = self.context.append_basic_block(parent, "forof.end");
        self.builder
            .build_unconditional_branch(header)
            .map_err(|e| anyhow!("for-of entry: {e:?}"))?;

        self.builder.position_at_end(header);
        let i = self
            .builder
            .build_load(i64t, idx_ptr, "forof.i")
            .map_err(|e| anyhow!("for-of load: {e:?}"))?;
        let i = match i {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("for-of counter is not i64: {other:?}"),
        };
        // Live length, reloaded per iteration (spec: visits appended items).
        let cur_items = crate::codegen::array::len_value(self, items)?;
        let more = self
            .builder
            .build_int_compare(
                inkwell::IntPredicate::ULT,
                i,
                cur_items,
                "forof.more",
            )
            .map_err(|e| anyhow!("for-of cmp: {e:?}"))?;
        self.builder
            .build_conditional_branch(more, body_bb, end)
            .map_err(|e| anyhow!("for-of branch: {e:?}"))?;

        self.builder.position_at_end(body_bb);
        // Boxed bindings (fresh `let` cells or shared plain-var cells):
        // refresh per iteration for `let`, then store through the cell.
        // Only `let` declarations get fresh cells — plain assignment
        // targets share the existing cell (spec: no new binding).
        let is_fresh_let = matches!(
            &fs.left,
            ForStatementLeft::VariableDeclaration(_)
        );
        let body_boxed = self.boxes.contains_key(&varname);
        let body_let_boxed = body_boxed && is_fresh_let;
        match varkind {
            ValKind::Num => {
                let data = crate::codegen::array::data_ptr(self, items)?;
                let el = crate::codegen::array::load_unchecked(self, data, i)?;
                if body_boxed {
                    if body_let_boxed {
                        self.refresh_box(&varname, false)?;
                    }
                    let b = *self.boxes.get(&varname).expect("loop box");
                    self.store_boxed(&varname, b, Val::Num(el))?;
                } else {
                    self.builder
                        .build_store(varslot.ptr, el)
                        .map_err(|e| anyhow!("for-of store: {e:?}"))?;
                }
            }
            ValKind::Arr => {
                // Map pair: fresh 2-element array per iteration.
                let kdata = crate::codegen::array::data_ptr(self, items)?;
                let k = crate::codegen::array::load_unchecked(self, kdata, i)?;
                let vals_arr = vals.expect("Map source carries vals");
                let vdata = crate::codegen::array::data_ptr(self, vals_arr)?;
                let v = crate::codegen::array::load_unchecked(self, vdata, i)?;
                let (pair, pair_data) =
                    crate::codegen::array::alloc_array(self, i64t.const_int(2, false))?;
                crate::codegen::array::store_unchecked(
                    self,
                    pair_data,
                    i64t.const_zero(),
                    k,
                )?;
                crate::codegen::array::store_unchecked(
                    self,
                    pair_data,
                    i64t.const_int(1, false),
                    v,
                )?;
                if body_boxed {
                    if body_let_boxed {
                        self.refresh_box(&varname, false)?;
                    }
                    let b = *self.boxes.get(&varname).expect("loop box");
                    self.store_boxed(&varname, b, Val::Arr(pair))?;
                } else {
                    self.builder
                        .build_store(varslot.ptr, pair)
                        .map_err(|e| anyhow!("for-of store: {e:?}"))?;
                }
            }
            ValKind::Obj | ValKind::Func => unreachable!("rejected above"),
            ValKind::Str => unreachable!("strings take the dedicated path"),
        }
        let body_d = self.scopes.len();
        self.push_scope();
        let inner_d = self.scopes.len();
        self.cont_stack.push((latch, inner_d));
        if let Err(e) = self.compile_loop_body(&fs.body, end, outer) {
            self.cont_stack.pop();
            self.pop_scope();
            self.pop_scope();
            return Err(e);
        }
        self.cont_stack.pop();
        if self.needs_terminator() {
            self.dispose_to(inner_d - 1)?;
        }
        self.pop_scope();
        if self.needs_terminator() {
            self.builder
                .build_unconditional_branch(latch)
                .map_err(|e| anyhow!("for-of latch: {e:?}"))?;
        }

        self.builder.position_at_end(latch);
        let cur = self
            .builder
            .build_load(i64t, idx_ptr, "forof.cur")
            .map_err(|e| anyhow!("for-of load: {e:?}"))?;
        let cur = match cur {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("for-of counter is not i64: {other:?}"),
        };
        let inc = self
            .builder
            .build_int_add(cur, i64t.const_int(1, false), "forof.inc")
            .map_err(|e| anyhow!("for-of inc: {e:?}"))?;
        self.builder
            .build_store(idx_ptr, inc)
            .map_err(|e| anyhow!("for-of store: {e:?}"))?;
        self.builder
            .build_unconditional_branch(header)
            .map_err(|e| anyhow!("for-of back: {e:?}"))?;

        self.builder.position_at_end(end);
        if self.needs_terminator() {
            self.dispose_to(outer)?;
        }
        self.pop_scope();
        self.pop_scope();
        let _ = varname;
        Ok(())
    }

    /// Bind a loop variable shared by the string/generator loop paths:
    /// `let` gets a fresh slot (boxed with initial cell when captured) or
    /// a plain alloca; plain targets resolve boxes-first. Returns
    /// `(name, slot, fresh_boxed_let)` — fresh lets refresh per iteration.
    fn bind_loop_var(
        &mut self,
        left: &ForStatementLeft<'_>,
        kind: ValKind,
        what: &str,
    ) -> Result<(String, VarSlot<'ctx>, bool)> {
        match left {
            ForStatementLeft::VariableDeclaration(decl) => {
                if decl.declarations.len() != 1 {
                    anyhow::bail!("{what} takes exactly one binding");
                }
                let d = &decl.declarations[0];
                let name = binding_name(&d.id);
                if name == "<destructuring-unsupported>" {
                    anyhow::bail!("destructuring in {what} needs binding patterns (planned)");
                }
                if d.init.is_some() {
                    anyhow::bail!("{what} binding takes no initializer");
                }
                if self.boxed_names.contains(&name) {
                    let slot = self.alloc_box(&name)?;
                    self.boxes.insert(
                        name.clone(),
                        BoxBinding { slot, kind, shape: None },
                    );
                    self.escaped.insert(name.clone());
                    self.scope_push_name(name.clone());
                    Ok((name, Self::ref_slot(slot, kind, None), true))
                } else {
                    let a = match kind {
                        ValKind::Num => self.alloca_entry(&name)?,
                        _ => self.alloca_ptr_entry(&name)?,
                    };
                    let slot = match kind {
                        ValKind::Num => Self::num_slot(a),
                        _ => Self::ref_slot(a, kind, None),
                    };
                    self.declare_var(name.clone(), slot);
                    Ok((name, slot, false))
                }
            }
            _ => match left.as_assignment_target() {
                Some(AssignmentTarget::AssignmentTargetIdentifier(id)) => {
                    let name = id.name.as_str().to_string();
                    if let Some(b) = self.boxes.get(&name).copied() {
                        if b.kind != kind {
                            anyhow::bail!("{what} kind mismatch for `{name}`");
                        }
                        Ok((name, Self::ref_slot(b.slot, kind, b.shape), false))
                    } else {
                        let slot = *self.vars.get(&name).ok_or_else(|| {
                            anyhow!("{what} over undefined variable `{name}`")
                        })?;
                        if slot.kind != kind {
                            anyhow::bail!("{what} kind mismatch for `{name}`");
                        }
                        Ok((name, slot, false))
                    }
                }
                _ => anyhow::bail!("{what} needs `let x` or a plain variable"),
            },
        }
    }

    /// Store a loop iteration value: fresh `let` cells refresh first,
    /// shared cells (plain targets) store in place, plain slots store.
    fn store_loop_var(
        &mut self,
        name: &str,
        slot: VarSlot<'ctx>,
        v: Val<'ctx>,
        fresh: bool,
    ) -> Result<()> {
        if self.boxes.contains_key(name) {
            if fresh {
                self.refresh_box(name, false)?;
            }
            let b = *self.boxes.get(name).expect("loop box");
            self.store_boxed(name, b, v)?;
            return Ok(());
        }
        let payload = match (v, slot.kind) {
            (Val::Num(f), ValKind::Num) => f.as_basic_value_enum(),
            (Val::Arr(p), ValKind::Arr)
            | (Val::Str(p), ValKind::Str)
            | (Val::Func(p), ValKind::Func) => p.as_basic_value_enum(),
            (Val::Obj { ptr, .. }, ValKind::Obj) => ptr.as_basic_value_enum(),
            _ => anyhow::bail!("loop value kind mismatch for `{name}`"),
        };
        self.builder
            .build_store(slot.ptr, payload)
            .map_err(|e| anyhow!("loop store: {e:?}"))?;
        Ok(())
    }

    /// `for (let x of gen())` — drives `next()` until `done`.
    pub(crate) fn compile_for_of_generator(
        &mut self,
        fs: &ForOfStatement<'_>,
        state: PointerValue<'ctx>,
        class: &str,
    ) -> Result<()> {
        let gname = class
            .strip_prefix("Generator$")
            .ok_or_else(|| anyhow!("not a generator"))?
            .to_string();
        let outer = self.scopes.len();
        self.push_scope();
        let (gen_name, varslot, gen_fresh) =
            self.bind_loop_var(&fs.left, ValKind::Num, "for-of")?;

        let parent = self.current_fn()?;
        let header = self.context.append_basic_block(parent, "genfor.cond");
        let body_bb = self.context.append_basic_block(parent, "genfor.body");
        let latch = self.context.append_basic_block(parent, "genfor.latch");
        let end = self.context.append_basic_block(parent, "genfor.end");
        self.builder
            .build_unconditional_branch(header)
            .map_err(|e| anyhow!("gen-for entry: {e:?}"))?;

        // header: r = next(); done? exit : body.
        self.builder.position_at_end(header);
        let r = crate::codegen::generator::lower_next(self, &gname, state)?;
        let (rptr, rshape) = match r {
            Val::Obj { ptr, shape } => (ptr, shape),
            _ => unreachable!("next() returns an object"),
        };
        let rshape_ty = self.shapes[rshape as usize].llvm_ty(self);
        let done_p = self
            .builder
            .build_struct_gep(rshape_ty, rptr, 1, "genfor.done.p")
            .map_err(|e| anyhow!("done gep: {e:?}"))?;
        let done = self
            .builder
            .build_load(self.context.f64_type(), done_p, "genfor.done")
            .map_err(|e| anyhow!("done load: {e:?}"))?;
        let done = match done {
            BasicValueEnum::FloatValue(v) => v,
            other => anyhow::bail!("done is not f64: {other:?}"),
        };
        let zero = self.const_f64(0.0);
        let finished = self
            .builder
            .build_float_compare(
                inkwell::FloatPredicate::ONE,
                done,
                zero,
                "genfor.finished",
            )
            .map_err(|e| anyhow!("done cmp: {e:?}"))?;
        // done != 0 → sequence over → `end`; else run the body.
        self.builder
            .build_conditional_branch(finished, end, body_bb)
            .map_err(|e| anyhow!("gen-for branch: {e:?}"))?;

        self.builder.position_at_end(body_bb);
        let value_p = self
            .builder
            .build_struct_gep(rshape_ty, rptr, 0, "genfor.value.p")
            .map_err(|e| anyhow!("value gep: {e:?}"))?;
        let value = self
            .builder
            .build_load(self.context.f64_type(), value_p, "genfor.value")
            .map_err(|e| anyhow!("value load: {e:?}"))?;
        let value = match value {
            BasicValueEnum::FloatValue(v) => v,
            other => anyhow::bail!("yielded value is not f64: {other:?}"),
        };
        self.store_loop_var(&gen_name, varslot, Val::Num(value), gen_fresh)?;
        self.push_scope();
        let inner_d = self.scopes.len();
        self.cont_stack.push((latch, inner_d));
        if let Err(e) = self.compile_loop_body(&fs.body, end, outer) {
            self.cont_stack.pop();
            self.pop_scope();
            self.pop_scope();
            return Err(e);
        }
        self.cont_stack.pop();
        if self.needs_terminator() {
            self.dispose_to(inner_d - 1)?;
        }
        self.pop_scope();
        if self.needs_terminator() {
            self.builder
                .build_unconditional_branch(latch)
                .map_err(|e| anyhow!("gen-for latch: {e:?}"))?;
        }
        self.builder.position_at_end(latch);
        self.builder
            .build_unconditional_branch(header)
            .map_err(|e| anyhow!("gen-for back: {e:?}"))?;
        self.builder.position_at_end(end);
        if self.needs_terminator() {
            self.dispose_to(outer)?;
        }
        self.pop_scope();
        Ok(())
    }

    /// `do { } while (t)` — body runs first; `continue` re-tests.
    pub(crate) fn compile_do_while(&mut self, dw: &DoWhileStatement<'_>) -> Result<()> {
        let parent = self.current_fn()?;
        let body_bb = self.context.append_basic_block(parent, "do.body");
        let cond_bb = self.context.append_basic_block(parent, "do.cond");
        let end_bb = self.context.append_basic_block(parent, "do.end");
        self.builder
            .build_unconditional_branch(body_bb)
            .map_err(|e| anyhow!("do entry: {e:?}"))?;

        self.builder.position_at_end(body_bb);
        let outer = self.scopes.len();
        self.push_scope();
        let body_d = self.scopes.len();
        self.cont_stack.push((cond_bb, body_d));
        let r = self.compile_loop_body(&dw.body, end_bb, outer);
        self.cont_stack.pop();
        if r.is_ok() && self.needs_terminator() {
            self.dispose_to(body_d - 1)?;
        }
        self.pop_scope();
        r?;
        if self.needs_terminator() {
            self.builder
                .build_unconditional_branch(cond_bb)
                .map_err(|e| anyhow!("do backedge: {e:?}"))?;
        }

        self.builder.position_at_end(cond_bb);
        let cond = self.truthy(&dw.test, "docond")?;
        self.builder
            .build_conditional_branch(cond, body_bb, end_bb)
            .map_err(|e| anyhow!("do branch: {e:?}"))?;
        self.builder.position_at_end(end_bb);
        Ok(())
    }

    /// `switch (d) { case v: …; default: … }` with fallthrough.
    /// Discriminant and case tests are numbers; tests evaluate in order
    /// until the first match (spec), then bodies run with fallthrough.
    /// `break` exits the switch; `continue` targets the outer loop.
    pub(crate) fn compile_switch(&mut self, sw: &SwitchStatement<'_>) -> Result<()> {
        let parent = self.current_fn()?;
        let disc = expect_num(self.compile_expression(&sw.discriminant)?, "switch")?;
        let end_bb = self.context.append_basic_block(parent, "switch.end");

        // Selection chain: one check block per case + default handling.
        let mut case_bbs = Vec::with_capacity(sw.cases.len());
        for _ in sw.cases.iter() {
            case_bbs.push(self.context.append_basic_block(parent, "switch.case"));
        }
        let mut default_bb = None;
        let mut check_bb = self.context.append_basic_block(parent, "switch.check");
        self.builder
            .build_unconditional_branch(check_bb)
            .map_err(|e| anyhow!("switch entry: {e:?}"))?;
        for (i, case) in sw.cases.iter().enumerate() {
            self.builder.position_at_end(check_bb);
            match &case.test {
                Some(t) => {
                    let tv = expect_num(self.compile_expression(t)?, "case")?;
                    let m = self
                        .builder
                        .build_float_compare(
                            inkwell::FloatPredicate::OEQ,
                            disc,
                            tv,
                            "switch.eq",
                        )
                        .map_err(|e| anyhow!("switch cmp: {e:?}"))?;
                    let next =
                        self.context.append_basic_block(parent, "switch.check");
                    self.builder
                        .build_conditional_branch(m, case_bbs[i], next)
                        .map_err(|e| anyhow!("switch br: {e:?}"))?;
                    check_bb = next;
                }
                None => {
                    if default_bb.is_some() {
                        anyhow::bail!("multiple default clauses in switch");
                    }
                    default_bb = Some(case_bbs[i]);
                    // Default participates in fallthrough position but
                    // selection continues past it.
                }
            }
        }
        self.builder.position_at_end(check_bb);
        self.builder
            .build_unconditional_branch(default_bb.unwrap_or(end_bb))
            .map_err(|e| anyhow!("switch default: {e:?}"))?;

        // Bodies run linearly with fallthrough; one shared scope.
        let outer = self.scopes.len();
        self.push_scope();
        let n = sw.cases.len();
        for (i, case) in sw.cases.iter().enumerate() {
            self.builder.position_at_end(case_bbs[i]);
            let r = self.compile_case_body(&case.consequent, end_bb, outer);
            if r.is_err() {
                self.pop_scope();
                return r;
            }
            if self.needs_terminator() {
                // Fallthrough (or trailing break out).
                let next = if i + 1 < n { case_bbs[i + 1] } else { end_bb };
                self.builder
                    .build_unconditional_branch(next)
                    .map_err(|e| anyhow!("switch fallthrough: {e:?}"))?;
            }
        }
        if self.needs_terminator() {
            self.dispose_to(outer)?;
        }
        self.pop_scope();

        self.builder.position_at_end(end_bb);
        Ok(())
    }

    /// Case-body statements: `break` exits the switch, `continue`
    /// resolves lazily against the enclosing loop stack.
    fn compile_case_body(
        &mut self,
        stmts: &[Statement<'_>],
        end_bb: inkwell::basic_block::BasicBlock<'ctx>,
        outer: usize,
    ) -> Result<()> {
        for s in stmts.iter() {
            // `break` exits the switch; `continue` needs the outer loop.
            // Thread outer depths: break abandons the switch scope.
            self.compile_loop_body(s, end_bb, outer)?;
            if !self.needs_terminator() {
                break;
            }
        }
        Ok(())
    }

    /// `for (i in arr)` yields numeric indices; objects need string
    /// keys (planned with string values).
    pub(crate) fn compile_for_in(&mut self, fi: &ForInStatement<'_>) -> Result<()> {
        let base = match self.compile_expression(&fi.right)? {
            Val::Func(_) => anyhow::bail!("for-in needs an object or array"),
            Val::Arr(p) => p,
            // Strings iterate indices like arrays (numeric, consistent).
            Val::Str(sptr) => {
                // Length check needs the array path — wrap: iterate the
                // string's byte length via a synthetic index walk below.
                // Simplest sound route: length as bound, indices as values.
                let (slen, _) = crate::codegen::strvals::load_parts(self, sptr)?;
                // NOTE: reuse the array loop by synthesizing nothing —
                // implement the walk directly on `slen`.
                return self.compile_for_in_str(&fi.left, &fi.body, slen);
            }
            Val::Obj { .. } => {
                anyhow::bail!("for-in over objects needs string keys (planned)")
            }
            Val::Num(_) => anyhow::bail!("for-in needs an object or array"),
        };
        // Loop variable (fresh `let` or existing), always numeric here.
        // Boxed `let` bindings get slots + initial cells; per-iteration
        // refresh happens in the body (like for-of).
        let is_fresh_let_in = matches!(
            &fi.left,
            ForStatementLeft::VariableDeclaration(_)
        );
        self.push_scope();
        let varslot = match &fi.left {
            ForStatementLeft::VariableDeclaration(decl) => {
                if decl.declarations.len() != 1 {
                    anyhow::bail!("for-in takes exactly one binding");
                }
                let d = &decl.declarations[0];
                let name = binding_name(&d.id);
                if d.init.is_some() {
                    anyhow::bail!("for-in binding takes no initializer");
                }
                if self.boxed_names.contains(&name) {
                    let slot = self.alloc_box(&name)?;
                    self.boxes.insert(
                        name.clone(),
                        BoxBinding { slot, kind: ValKind::Num, shape: None },
                    );
                    self.escaped.insert(name.clone());
                    self.scope_push_name(name.clone());
                    Self::ref_slot(slot, ValKind::Num, None)
                } else {
                    let a = self.alloca_entry(&name)?;
                    let slot = Self::num_slot(a);
                    self.declare_var(name, slot);
                    slot
                }
            }
            _ => match fi.left.as_assignment_target() {
                Some(AssignmentTarget::AssignmentTargetIdentifier(id)) => {
                    let name = id.name.as_str().to_string();
                    if let Some(b) = self.boxes.get(&name).copied() {
                        if b.kind != ValKind::Num {
                            anyhow::bail!("for-in yields numbers in V0");
                        }
                        Self::ref_slot(b.slot, ValKind::Num, None)
                    } else {
                        let slot = *self
                            .vars
                            .get(&name)
                            .ok_or_else(|| anyhow!("for-in over undefined variable `{name}`"))?;
                        if slot.kind != ValKind::Num {
                            anyhow::bail!("for-in yields numbers in V0");
                        }
                        slot
                    }
                }
                _ => anyhow::bail!("for-in needs `let x` or a plain variable"),
            },
        };

        let parent = self.current_fn()?;
        let i64t = self.context.i64_type();
        let outer = self.scopes.len();
        let idx_ptr = self.alloca_entry("forin.idx")?;
        self.builder
            .build_store(idx_ptr, i64t.const_zero())
            .map_err(|e| anyhow!("for-in store: {e:?}"))?;
        let header = self.context.append_basic_block(parent, "forin.cond");
        let body_bb = self.context.append_basic_block(parent, "forin.body");
        let latch = self.context.append_basic_block(parent, "forin.latch");
        let end = self.context.append_basic_block(parent, "forin.end");
        self.builder
            .build_unconditional_branch(header)
            .map_err(|e| anyhow!("for-in entry: {e:?}"))?;

        self.builder.position_at_end(header);
        let i = self
            .builder
            .build_load(i64t, idx_ptr, "forin.i")
            .map_err(|e| anyhow!("for-in load: {e:?}"))?;
        let i = match i {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("for-in counter is not i64: {other:?}"),
        };
        let len = crate::codegen::array::len_value(self, base)?;
        let more = self
            .builder
            .build_int_compare(inkwell::IntPredicate::ULT, i, len, "forin.more")
            .map_err(|e| anyhow!("for-in cmp: {e:?}"))?;
        self.builder
            .build_conditional_branch(more, body_bb, end)
            .map_err(|e| anyhow!("for-in branch: {e:?}"))?;

        self.builder.position_at_end(body_bb);
        let idx_f = self
            .builder
            .build_unsigned_int_to_float(i, self.context.f64_type(), "forin.idx")
            .map_err(|e| anyhow!("for-in cvt: {e:?}"))?;
        // Boxed: fresh cell for `let`, shared cell for plain targets.
        let in_name = match &fi.left {
            ForStatementLeft::VariableDeclaration(decl) => {
                binding_name(&decl.declarations[0].id)
            }
            _ => match fi.left.as_assignment_target() {
                Some(AssignmentTarget::AssignmentTargetIdentifier(id)) => {
                    id.name.as_str().to_string()
                }
                _ => String::new(),
            },
        };
        if self.boxes.contains_key(&in_name) {
            if is_fresh_let_in {
                self.refresh_box(&in_name, false)?;
            }
            let b = *self.boxes.get(&in_name).expect("loop box");
            self.store_boxed(&in_name, b, Val::Num(idx_f))?;
        } else {
            self.builder
                .build_store(varslot.ptr, idx_f)
                .map_err(|e| anyhow!("for-in store: {e:?}"))?;
        }
        self.push_scope();
        let inner_d = self.scopes.len();
        self.cont_stack.push((latch, inner_d));
        if let Err(e) = self.compile_loop_body(&fi.body, end, outer) {
            self.cont_stack.pop();
            self.pop_scope();
            self.pop_scope();
            return Err(e);
        }
        if self.needs_terminator() {
            self.dispose_to(inner_d - 1)?;
        }
        self.pop_scope();
        if self.needs_terminator() {
            self.builder
                .build_unconditional_branch(latch)
                .map_err(|e| anyhow!("for-in latch: {e:?}"))?;
        }

        self.builder.position_at_end(latch);
        let cur = self
            .builder
            .build_load(i64t, idx_ptr, "forin.cur")
            .map_err(|e| anyhow!("for-in load: {e:?}"))?;
        let cur = match cur {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("for-in counter is not i64: {other:?}"),
        };
        let inc = self
            .builder
            .build_int_add(cur, i64t.const_int(1, false), "forin.inc")
            .map_err(|e| anyhow!("for-in inc: {e:?}"))?;
        self.builder
            .build_store(idx_ptr, inc)
            .map_err(|e| anyhow!("for-in store: {e:?}"))?;
        self.builder
            .build_unconditional_branch(header)
            .map_err(|e| anyhow!("for-in back: {e:?}"))?;

        self.builder.position_at_end(end);
        if self.needs_terminator() {
            self.dispose_to(outer)?;
        }
        self.pop_scope();
        Ok(())
    }

    /// `for (let k in "abc")` — byte indices as numbers (strings are
    /// immutable, so the bound is captured once, unlike arrays).
    pub(crate) fn compile_for_in_str(
        &mut self,
        left: &ForStatementLeft<'_>,
        body: &Statement<'_>,
        slen: inkwell::values::IntValue<'ctx>,
    ) -> Result<()> {
        let i64t = self.context.i64_type();
        self.push_scope();
        let (in_name, varslot, in_fresh) =
            self.bind_loop_var(left, ValKind::Num, "for-in")?;
        let parent = self.current_fn()?;
        let outer = self.scopes.len();
        let idx_ptr = self.alloca_entry("forin.idx")?;
        self.builder
            .build_store(idx_ptr, i64t.const_zero())
            .map_err(|e| anyhow!("for-in store: {e:?}"))?;
        let header = self.context.append_basic_block(parent, "forin.cond");
        let body_bb = self.context.append_basic_block(parent, "forin.body");
        let latch = self.context.append_basic_block(parent, "forin.latch");
        let end = self.context.append_basic_block(parent, "forin.end");
        self.builder
            .build_unconditional_branch(header)
            .map_err(|e| anyhow!("for-in entry: {e:?}"))?;
        self.builder.position_at_end(header);
        let i = self
            .builder
            .build_load(i64t, idx_ptr, "forin.i")
            .map_err(|e| anyhow!("for-in load: {e:?}"))?;
        let i = match i {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("for-in counter is not i64: {other:?}"),
        };
        let more = self
            .builder
            .build_int_compare(inkwell::IntPredicate::ULT, i, slen, "forin.more")
            .map_err(|e| anyhow!("for-in cmp: {e:?}"))?;
        self.builder
            .build_conditional_branch(more, body_bb, end)
            .map_err(|e| anyhow!("for-in branch: {e:?}"))?;
        self.builder.position_at_end(body_bb);
        let idx_f = self
            .builder
            .build_unsigned_int_to_float(i, self.context.f64_type(), "forin.idx")
            .map_err(|e| anyhow!("for-in cvt: {e:?}"))?;
        self.store_loop_var(&in_name, varslot, Val::Num(idx_f), in_fresh)?;
        self.push_scope();
        let inner_d = self.scopes.len();
        self.cont_stack.push((latch, inner_d));
        if let Err(e) = self.compile_loop_body(body, end, outer) {
            self.cont_stack.pop();
            self.pop_scope();
            self.pop_scope();
            return Err(e);
        }
        self.cont_stack.pop();
        if self.needs_terminator() {
            self.dispose_to(inner_d - 1)?;
        }
        self.pop_scope();
        if self.needs_terminator() {
            self.builder
                .build_unconditional_branch(latch)
                .map_err(|e| anyhow!("for-in latch: {e:?}"))?;
        }
        self.builder.position_at_end(latch);
        let cur = self
            .builder
            .build_load(i64t, idx_ptr, "forin.cur")
            .map_err(|e| anyhow!("for-in load: {e:?}"))?;
        let cur = match cur {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("for-in counter is not i64: {other:?}"),
        };
        let inc = self
            .builder
            .build_int_add(cur, i64t.const_int(1, false), "forin.inc")
            .map_err(|e| anyhow!("for-in inc: {e:?}"))?;
        self.builder
            .build_store(idx_ptr, inc)
            .map_err(|e| anyhow!("for-in store: {e:?}"))?;
        self.builder
            .build_unconditional_branch(header)
            .map_err(|e| anyhow!("for-in back: {e:?}"))?;
        self.builder.position_at_end(end);
        if self.needs_terminator() {
            self.dispose_to(outer)?;
        }
        self.pop_scope();
        Ok(())
    }

    /// `for (let ch of str)` — iterates UTF-8 code points (spec), each
    /// yielded as a 1-char string. Byte offset advances by lead length.
    pub(crate) fn compile_for_of_str(
        &mut self,
        fs: &ForOfStatement<'_>,
        base: PointerValue<'ctx>,
    ) -> Result<()> {
        let i64t = self.context.i64_type();
        let (slen, sdata) = crate::codegen::strvals::load_parts(self, base)?;
        // Loop variable (fresh `let` or existing Str binding).
        self.push_scope();
        let (str_name, varslot, str_fresh) =
            self.bind_loop_var(&fs.left, ValKind::Str, "for-of")?;
        let outer = self.scopes.len();
        let parent = self.current_fn()?;
        let idx_ptr = self.alloca_i64_entry("forstr.idx")?;
        self.builder
            .build_store(idx_ptr, i64t.const_zero())
            .map_err(|e| anyhow!("for-of store: {e:?}"))?;
        let header = self.context.append_basic_block(parent, "forstr.cond");
        let body_bb = self.context.append_basic_block(parent, "forstr.body");
        let latch = self.context.append_basic_block(parent, "forstr.latch");
        let end = self.context.append_basic_block(parent, "forstr.end");
        self.builder
            .build_unconditional_branch(header)
            .map_err(|e| anyhow!("for-of entry: {e:?}"))?;

        self.builder.position_at_end(header);
        let i = self
            .builder
            .build_load(i64t, idx_ptr, "forstr.i")
            .map_err(|e| anyhow!("for-of load: {e:?}"))?;
        let i = match i {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("for-of counter is not i64: {other:?}"),
        };
        let more = self
            .builder
            .build_int_compare(inkwell::IntPredicate::ULT, i, slen, "forstr.more")
            .map_err(|e| anyhow!("for-of cmp: {e:?}"))?;
        self.builder
            .build_conditional_branch(more, body_bb, end)
            .map_err(|e| anyhow!("for-of branch: {e:?}"))?;

        self.builder.position_at_end(body_bb);
        // Lead byte → char length (1/2/3/4).
        let lead_p = unsafe {
            self.builder.build_in_bounds_gep(
                self.context.i8_type(),
                sdata,
                &[i],
                "forstr.lead.p",
            )
        }
        .map_err(|e| anyhow!("for-of gep: {e:?}"))?;
        let lead = self
            .builder
            .build_load(self.context.i8_type(), lead_p, "forstr.lead")
            .map_err(|e| anyhow!("for-of load: {e:?}"))?;
        let lead = match lead {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("byte is not i8: {other:?}"),
        };
        let leadw = self
            .builder
            .build_int_z_extend(lead, i64t, "forstr.lead.w")
            .map_err(|e| anyhow!("for-of zext: {e:?}"))?;
        let is1 = self
            .builder
            .build_int_compare(
                inkwell::IntPredicate::ULT,
                leadw,
                i64t.const_int(0x80, false),
                "forstr.is1",
            )
            .map_err(|e| anyhow!("for-of cmp: {e:?}"))?;
        let is2 = self
            .builder
            .build_int_compare(
                inkwell::IntPredicate::ULT,
                leadw,
                i64t.const_int(0xE0, false),
                "forstr.is2",
            )
            .map_err(|e| anyhow!("for-of cmp: {e:?}"))?;
        let is3 = self
            .builder
            .build_int_compare(
                inkwell::IntPredicate::ULT,
                leadw,
                i64t.const_int(0xF0, false),
                "forstr.is3",
            )
            .map_err(|e| anyhow!("for-of cmp: {e:?}"))?;
        // Nested selects, innermost first.
        let pick34 = self
            .builder
            .build_select(
                is3,
                i64t.const_int(3, false),
                i64t.const_int(4, false),
                "forstr.pick34",
            )
            .map_err(|e| anyhow!("for-of select: {e:?}"))?;
        let pick34 = match pick34 {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("pick is not i64: {other:?}"),
        };
        let pick234 = self
            .builder
            .build_select(
                is2,
                i64t.const_int(2, false),
                pick34,
                "forstr.pick234",
            )
            .map_err(|e| anyhow!("for-of select: {e:?}"))?;
        let pick234 = match pick234 {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("pick is not i64: {other:?}"),
        };
        let charlen = self
            .builder
            .build_select(
                is1,
                i64t.const_int(1, false),
                pick234,
                "forstr.charlen",
            )
            .map_err(|e| anyhow!("for-of select: {e:?}"))?;
        let charlen = match charlen {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("charlen is not i64: {other:?}"),
        };
        // Copy the char bytes into a fresh 5-byte buffer + NUL.
        let chbuf = crate::codegen::heap::ts_alloc(self, i64t.const_int(5, false), "forstr.ch")?;
        let src = unsafe {
            self.builder.build_in_bounds_gep(
                self.context.i8_type(),
                sdata,
                &[i],
                "forstr.src",
            )
        }
        .map_err(|e| anyhow!("for-of gep: {e:?}"))?;
        // Byte-by-byte conditional copy (charlen ≤ 4, unrolled by select).
        let c0 = load_byte_at(self, sdata, i)?;
        store_byte_at(self, chbuf, i64t.const_zero(), c0)?;
        for k in 1..4u64 {
            let kk = i64t.const_int(k, false);
            let want = self
                .builder
                .build_int_compare(
                    inkwell::IntPredicate::UGT,
                    charlen,
                    kk,
                    "forstr.want",
                )
                .map_err(|e| anyhow!("for-of cmp: {e:?}"))?;
            let do_bb = self.context.append_basic_block(parent, "forstr.cp");
            let skip_bb = self.context.append_basic_block(parent, "forstr.skip");
            let cont_bb = self.context.append_basic_block(parent, "forstr.cont");
            self.builder
                .build_conditional_branch(want, do_bb, skip_bb)
                .map_err(|e| anyhow!("for-of br: {e:?}"))?;
            self.builder.position_at_end(do_bb);
            let si = self
                .builder
                .build_int_add(i, kk, "forstr.si")
                .map_err(|e| anyhow!("for-of add: {e:?}"))?;
            let cb = load_byte_at(self, sdata, si)?;
            store_byte_at(self, chbuf, kk, cb)?;
            self.builder
                .build_unconditional_branch(cont_bb)
                .map_err(|e| anyhow!("for-of cont: {e:?}"))?;
            self.builder.position_at_end(skip_bb);
            self.builder
                .build_unconditional_branch(cont_bb)
                .map_err(|e| anyhow!("for-of cont: {e:?}"))?;
            self.builder.position_at_end(cont_bb);
        }
        // NUL-terminate at charlen.
        let nul_at = unsafe {
            self.builder.build_in_bounds_gep(
                self.context.i8_type(),
                chbuf,
                &[charlen],
                "forstr.nul",
            )
        }
        .map_err(|e| anyhow!("for-of gep: {e:?}"))?;
        self.builder
            .build_store(nul_at, self.context.i8_type().const_zero())
            .map_err(|e| anyhow!("nul store: {e:?}"))?;
        let chobj = crate::codegen::strvals::wrap_parts(self, chbuf, charlen)?;
        self.store_loop_var(&str_name, varslot, Val::Str(chobj), str_fresh)?;
        self.push_scope();
        let inner_d = self.scopes.len();
        if let Err(e) = self.compile_loop_body(&fs.body, end, outer) {
            self.pop_scope();
            self.pop_scope();
            return Err(e);
        }
        self.cont_stack.pop();
        if self.needs_terminator() {
            self.dispose_to(inner_d - 1)?;
        }
        self.pop_scope();
        if self.needs_terminator() {
            self.builder
                .build_unconditional_branch(latch)
                .map_err(|e| anyhow!("for-of latch: {e:?}"))?;
        }

        self.builder.position_at_end(latch);
        let adv = self
            .builder
            .build_int_add(i, charlen, "forstr.adv")
            .map_err(|e| anyhow!("for-of add: {e:?}"))?;
        self.builder
            .build_store(idx_ptr, adv)
            .map_err(|e| anyhow!("for-of store: {e:?}"))?;
        self.builder
            .build_unconditional_branch(header)
            .map_err(|e| anyhow!("for-of back: {e:?}"))?;

        self.builder.position_at_end(end);
        if self.needs_terminator() {
            self.dispose_to(outer)?;
        }
        self.pop_scope();
        Ok(())
    }
}

fn load_byte_at<'ctx>(
    gen: &mut Gen<'ctx>,
    data: PointerValue<'ctx>,
    at: IntValue<'ctx>,
) -> Result<IntValue<'ctx>> {
    let p = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.i8_type(),
            data,
            &[at],
            "str.byte.p",
        )
    }
    .map_err(|e| anyhow!("byte gep: {e:?}"))?;
    let b = gen
        .builder
        .build_load(gen.context.i8_type(), p, "str.byte")
        .map_err(|e| anyhow!("byte load: {e:?}"))?;
    match b {
        BasicValueEnum::IntValue(v) => Ok(v),
        other => anyhow::bail!("byte is not i8: {other:?}"),
    }
}

fn store_byte_at<'ctx>(
    gen: &mut Gen<'ctx>,
    data: PointerValue<'ctx>,
    at: IntValue<'ctx>,
    v: IntValue<'ctx>,
) -> Result<()> {
    let p = unsafe {
        gen.builder.build_in_bounds_gep(
            gen.context.i8_type(),
            data,
            &[at],
            "str.bstore.p",
        )
    }
    .map_err(|e| anyhow!("byte gep: {e:?}"))?;
    gen.builder
        .build_store(p, v)
        .map_err(|e| anyhow!("byte store: {e:?}"))?;
    Ok(())
}
