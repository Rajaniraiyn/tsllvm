use super::*;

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
                // Functions return `double`; arrays are not returnable
                // yet (needs fat-pointer ABI — planned).
                let v = match &rs.argument {
                    Some(e) => {
                        let compiled = self.compile_expression(e)?;
                        expect_num(compiled, "return")?
                    }
                    None => self.const_f64(0.0),
                };
                // `return` abandons every scope: dispose everything live.
                self.dispose_to(0)?;
                self.builder
                    .build_return(Some(&v))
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
            // Autofree: clean bindings allocate literals on the stack.
            let stack = !self.escaped.contains(&name);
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
            // Inferred `number[]` for unannotated array literals.
            let declared = match (annotated, kind) {
                (LangType::Unknown, ValKind::Arr) => LangType::NumberArray,
                _ => annotated,
            };
            let hint: Option<NumericHint> = match &d.init {
                Some(Expression::NumericLiteral(n)) => Some(infer_numeric_literal(n.value)),
                _ => None,
            };
            self.type_notes.push(TypeNote::new(&name, declared, hint));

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
                    Val::Arr(p) => {
                        self.builder
                            .build_store(fp, p)
                            .map_err(|e| anyhow!("store {name}: {e:?}"))?;
                        self.declare_var(
                            name,
                            Self::ref_slot(fp, ValKind::Arr, None),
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
                    self.declare_var(name, Self::num_slot(alloca));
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

        if let Some(init) = &fs.init {
            if let ForStatementInit::VariableDeclaration(decl) = init {
                self.compile_var_decl(decl)?;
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
            Val::Num(_) => anyhow::bail!("for-of needs an iterable (number[]/Set/Map)"),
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
                let slot = match src_kind {
                    ValKind::Num => {
                        let a = self.alloca_entry(&name)?;
                        Self::num_slot(a)
                    }
                    ValKind::Arr => {
                        let a = self.alloca_ptr_entry(&name)?;
                        Self::ref_slot(a, ValKind::Arr, None)
                    }
                    ValKind::Obj => {
                        anyhow::bail!("for-of yields numbers or [k,v] pairs only")
                    }
                };
                self.declare_var(name.clone(), slot);
                (name, src_kind, slot)
            }
            _ => match fs.left.as_assignment_target() {
                Some(AssignmentTarget::AssignmentTargetIdentifier(id)) => {
                    let name = id.name.as_str().to_string();
                    let slot = *self
                        .vars
                        .get(&name)
                        .ok_or_else(|| anyhow!("for-of over undefined variable `{name}`"))?;
                    if slot.kind != src_kind {
                        anyhow::bail!("for-of kind mismatch for `{name}`");
                    }
                    (name, slot.kind, slot)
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
        match varkind {
            ValKind::Num => {
                let data = crate::codegen::array::data_ptr(self, items)?;
                let el = crate::codegen::array::load_unchecked(self, data, i)?;
                self.builder
                    .build_store(varslot.ptr, el)
                    .map_err(|e| anyhow!("for-of store: {e:?}"))?;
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
                self.builder
                    .build_store(varslot.ptr, pair)
                    .map_err(|e| anyhow!("for-of store: {e:?}"))?;
            }
            ValKind::Obj => unreachable!("rejected above"),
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
        let varslot = match &fs.left {
            ForStatementLeft::VariableDeclaration(decl) => {
                if decl.declarations.len() != 1 {
                    anyhow::bail!("for-of takes exactly one binding");
                }
                let d = &decl.declarations[0];
                let name = binding_name(&d.id);
                if d.init.is_some() {
                    anyhow::bail!("for-of binding takes no initializer");
                }
                let a = self.alloca_entry(&name)?;
                let slot = Self::num_slot(a);
                self.declare_var(name, slot);
                slot
            }
            _ => match fs.left.as_assignment_target() {
                Some(AssignmentTarget::AssignmentTargetIdentifier(id)) => {
                    let name = id.name.as_str().to_string();
                    let slot = *self
                        .vars
                        .get(&name)
                        .ok_or_else(|| anyhow!("for-of over undefined variable `{name}`"))?;
                    if slot.kind != ValKind::Num {
                        anyhow::bail!("generator yields numbers in V0");
                    }
                    slot
                }
                _ => anyhow::bail!("for-of needs `let x` or a plain variable"),
            },
        };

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
        self.builder
            .build_store(varslot.ptr, value)
            .map_err(|e| anyhow!("gen-for store: {e:?}"))?;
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
            Val::Arr(p) => p,
            Val::Obj { .. } => {
                anyhow::bail!("for-in over objects needs string keys (planned)")
            }
            Val::Num(_) => anyhow::bail!("for-in needs an object or array"),
        };
        // Loop variable (fresh `let` or existing), always numeric here.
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
                let a = self.alloca_entry(&name)?;
                let slot = Self::num_slot(a);
                self.declare_var(name, slot);
                slot
            }
            _ => match fi.left.as_assignment_target() {
                Some(AssignmentTarget::AssignmentTargetIdentifier(id)) => {
                    let name = id.name.as_str().to_string();
                    let slot = *self
                        .vars
                        .get(&name)
                        .ok_or_else(|| anyhow!("for-in over undefined variable `{name}`"))?;
                    if slot.kind != ValKind::Num {
                        anyhow::bail!("for-in yields numbers in V0");
                    }
                    slot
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
        self.builder
            .build_store(varslot.ptr, idx_f)
            .map_err(|e| anyhow!("for-in store: {e:?}"))?;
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
}
