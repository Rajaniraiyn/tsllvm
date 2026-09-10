use super::*;

impl<'ctx> Gen<'ctx> {
    // -- statements -------------------------------------------------------

    pub(crate) fn compile_statement(&mut self, stmt: &Statement<'_>) -> Result<()> {
        match stmt {
            Statement::VariableDeclaration(decl) => self.compile_var_decl(decl),
            Statement::FunctionDeclaration(_) | Statement::ExportDeclaration(_) => Ok(()),
            Statement::BlockStatement(block) => {
                self.push_scope();
                for s in block.body.iter() {
                    self.compile_statement(s)?;
                    if !self.needs_terminator() {
                        break;
                    }
                }
                self.pop_scope();
                Ok(())
            }
            Statement::ExpressionStatement(es) => {
                self.compile_expression(&es.expression)?;
                Ok(())
            }
            Statement::ReturnStatement(rs) => {
                let v = match &rs.argument {
                    Some(e) => self.compile_expression(e)?,
                    None => self.const_f64(0.0),
                };
                self.builder
                    .build_return(Some(&v))
                    .map_err(|e| anyhow!("return: {e:?}"))?;
                Ok(())
            }
            Statement::IfStatement(is) => self.compile_if(is),
            Statement::WhileStatement(ws) => self.compile_while(ws),
            Statement::ForStatement(fs) => self.compile_for(fs),
            Statement::BreakStatement(_) | Statement::ContinueStatement(_) => {
                anyhow::bail!("break/continue only inside for/while")
            }
            Statement::ClassDeclaration(_)
            | Statement::SwitchStatement(_)
            | Statement::TryStatement(_)
            | Statement::ThrowStatement(_)
            | Statement::DoWhileStatement(_)
            | Statement::ForInStatement(_)
            | Statement::ForOfStatement(_)
            | Statement::LabeledStatement(_)
            | Statement::WithStatement(_) => {
                anyhow::bail!("unsupported statement in V0: {}", stmt_name(stmt))
            }
            _ if is_erasable(stmt) => Ok(()),
            _ => anyhow::bail!("unsupported statement in V0: {}", stmt_name(stmt)),
        }
    }

    pub(crate) fn compile_var_decl(&mut self, decl: &VariableDeclaration<'_>) -> Result<()> {
        for d in decl.declarations.iter() {
            let name = binding_name(&d.id);
            if name == "<destructuring-unsupported>" {
                anyhow::bail!("destructuring not supported in V0");
            }
            let declared = d
                .type_annotation
                .as_ref()
                .map_or(LangType::Unknown, |a| from_ts_annotation(&a.type_annotation));
            let init_v = match &d.init {
                Some(e) => self.compile_expression(e)?,
                None => self.const_f64(0.0),
            };
            let hint: Option<NumericHint> = match &d.init {
                Some(Expression::NumericLiteral(n)) => Some(infer_numeric_literal(n.value)),
                _ => None,
            };
            self.type_notes.push(TypeNote::new(&name, declared, hint));

            let alloca = self.alloca_entry(&name)?;
            self.builder
                .build_store(alloca, init_v)
                .map_err(|e| anyhow!("store {name}: {e:?}"))?;
            self.declare_var(name, alloca);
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
        self.push_scope();
        let r = self.compile_loop_body(&ws.body, cond_bb, end_bb);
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
        let r = self.compile_loop_body(&fs.body, latch_bb, end_bb);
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
        self.pop_scope();
        Ok(())
    }

    /// Body compiler with `break` → `break_bb`, `continue` → `cont_bb`.
    pub(crate) fn compile_loop_body(
        &mut self,
        stmt: &Statement<'_>,
        cont_bb: inkwell::basic_block::BasicBlock<'ctx>,
        break_bb: inkwell::basic_block::BasicBlock<'ctx>,
    ) -> Result<()> {
        match stmt {
            Statement::BreakStatement(_) => {
                self.builder
                    .build_unconditional_branch(break_bb)
                    .map_err(|e| anyhow!("break: {e:?}"))?;
                Ok(())
            }
            Statement::ContinueStatement(_) => {
                self.builder
                    .build_unconditional_branch(cont_bb)
                    .map_err(|e| anyhow!("continue: {e:?}"))?;
                Ok(())
            }
            Statement::BlockStatement(block) => {
                for s in block.body.iter() {
                    self.compile_loop_body(s, cont_bb, break_bb)?;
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
                self.compile_loop_body(&is.consequent, cont_bb, break_bb)?;
                if self.needs_terminator() {
                    self.builder
                        .build_unconditional_branch(merge_bb)
                        .map_err(|e| anyhow!("then merge: {e:?}"))?;
                }
                self.builder.position_at_end(else_bb);
                if let Some(alt) = &is.alternate {
                    self.compile_loop_body(alt, cont_bb, break_bb)?;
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
}
