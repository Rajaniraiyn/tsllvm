//! Statement lowering.

use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn stmts(&mut self, stmts: &[Statement<'_>]) -> Result<()> {
        self.function_body(stmts)
    }

    pub(super) fn enter_lexicals(&mut self, stmts: &[Statement<'_>]) {
        for s in stmts {
            match s {
                Statement::ClassDeclaration(class) if let Some(id) = &class.id => {
                    self.reset_lexical(id);
                }
                Statement::VariableDeclaration(d) if d.kind.is_lexical() => {
                    for decl in &d.declarations {
                        self.reset_pattern(&decl.id);
                    }
                }
                Statement::FunctionDeclaration(f)
                    if let Some(sym) = self.m.closures.declaration_symbol(f)
                        && let Some(&target) = self.m.closures.declarations.get(&sym)
                        && self.m.fns[target].block_declaration =>
                {
                    self.reset_binding(sym);
                }
                _ => {}
            }
        }
    }

    pub(super) fn emit_stmts(&mut self, stmts: &[Statement<'_>]) -> Result<()> {
        for s in stmts {
            if self.terminated {
                self.flow.discard_span(self.body_id, s.span());
            } else {
                self.stmt(s)?;
            }
        }
        Ok(())
    }

    pub(super) fn stmt(&mut self, s: &Statement<'_>) -> Result<()> {
        self.with_span(s.span(), |g| g.stmt_at(s))
    }

    fn stmt_at(&mut self, s: &Statement<'_>) -> Result<()> {
        let labels = std::mem::take(&mut self.pending_labels);
        let is_loop = matches!(
            s,
            Statement::WhileStatement(_)
                | Statement::DoWhileStatement(_)
                | Statement::ForStatement(_)
                | Statement::ForInStatement(_)
                | Statement::ForOfStatement(_)
        );
        if !labels.is_empty()
            && !is_loop
            && !matches!(
                s,
                Statement::BlockStatement(_)
                    | Statement::LabeledStatement(_)
                    | Statement::SwitchStatement(_)
            )
        {
            // Any labeled statement is a `break` target (ECMA-262 14.13).
            let exit = self.block();
            self.targets.push(LoopTarget {
                labels,
                brk: exit.clone(),
                cont: None,
                unlabeled_break: false,
                finally_depth: self.finalizers.len(),
                close_on_break: false,
            });
            self.stmt(s)?;
            self.targets.pop();
            self.start(&exit);
            return Ok(());
        }
        match s {
            Statement::ClassDeclaration(class) => self.class_decl(class),
            Statement::EmptyStatement(_)
            | Statement::DebuggerStatement(_)
            | Statement::TSInterfaceDeclaration(_)
            | Statement::TSTypeAliasDeclaration(_) => Ok(()),
            Statement::TSEnumDeclaration(decl) if decl.declare => Ok(()),
            Statement::FunctionDeclaration(f) => {
                if let Some(&(lexical, Some(alias))) = self.m.closures.legacy.get(&f.span.start) {
                    let value = self.load_binding(lexical);
                    self.store_binding(alias, &value);
                }
                Ok(())
            }
            Statement::ImportDeclaration(_)
            | Statement::ExportDeclaration(_)
            | Statement::ExportNamedDeclaration(_)
            | Statement::ExportFromDeclaration(_)
            | Statement::ExportAllDeclaration(_)
            | Statement::ExportDefaultDeclaration(_) => self.module_statement(s),
            Statement::ExpressionStatement(e) => {
                if let Expression::CallExpression(call) = unwrap(&e.expression)
                    && self.require_call(call, false)?.is_some()
                {
                    return Ok(());
                }
                let value = self.expr(&e.expression)?;
                self.save_eval_result(&value);
                Ok(())
            }
            Statement::VariableDeclaration(d) => self.var_decl(d),
            Statement::BlockStatement(b) => {
                if labels.is_empty() {
                    return self.stmts(&b.body);
                }
                let exit = self.block();
                self.targets.push(LoopTarget {
                    labels,
                    brk: exit.clone(),
                    cont: None,
                    unlabeled_break: false,
                    finally_depth: self.finalizers.len(),
                    close_on_break: false,
                });
                self.stmts(&b.body)?;
                self.targets.pop();
                self.start(&exit);
                Ok(())
            }
            Statement::IfStatement(i) => {
                if let Some(condition) = self.static_condition(&i.test) {
                    self.reset_eval_result();
                    let discarded = if condition {
                        i.alternate.as_ref()
                    } else {
                        Some(&i.consequent)
                    };
                    if let Some(discarded) = discarded {
                        self.flow.discard_span(self.body_id, discarded.span());
                    }
                    let branch = if condition {
                        Some(&i.consequent)
                    } else {
                        i.alternate.as_ref()
                    };
                    return branch.map_or(Ok(()), |stmt| self.stmt(stmt));
                }
                let t = self.expr(&i.test)?;
                self.reset_eval_result();
                let c = self.truthy(&t);
                let then_b = self.block();
                let else_b = self.block();
                let join = if i.alternate.is_some() {
                    self.block()
                } else {
                    else_b.clone()
                };
                self.term(format!("cf.cond_br {c}, {then_b}, {else_b}"));
                self.start(&then_b);
                self.stmt(&i.consequent)?;
                self.jump(&join);
                if let Some(a) = &i.alternate {
                    self.start(&else_b);
                    self.stmt(a)?;
                    self.jump(&join);
                }
                self.start(&join);
                Ok(())
            }
            Statement::WhileStatement(w) => {
                self.reset_eval_result();
                if self.static_condition(&w.test) == Some(false) {
                    self.flow.discard_span(self.body_id, w.body.span());
                    return Ok(());
                }
                let cond = self.block();
                let body = self.block();
                let exit = self.block();
                self.start(&cond);
                let t = self.expr(&w.test)?;
                let c = self.truthy(&t);
                self.term(format!("cf.cond_br {c}, {body}, {exit}"));
                self.start(&body);
                self.loop_body(labels, &exit, &cond, &w.body)?;
                self.jump(&cond);
                self.start(&exit);
                Ok(())
            }
            Statement::DoWhileStatement(w) => {
                self.reset_eval_result();
                let body = self.block();
                let cond = self.block();
                let exit = self.block();
                self.start(&body);
                self.loop_body(labels, &exit, &cond, &w.body)?;
                self.start(&cond);
                let t = self.expr(&w.test)?;
                let c = self.truthy(&t);
                self.term(format!("cf.cond_br {c}, {body}, {exit}"));
                self.start(&exit);
                Ok(())
            }
            Statement::ForStatement(f) => {
                self.reset_eval_result();
                self.for_loop(f, labels)
            }
            Statement::ForInStatement(f) => {
                self.reset_eval_result();
                self.for_in(f, labels)
            }
            Statement::ForOfStatement(f) => {
                self.reset_eval_result();
                self.for_of(f, labels)
            }
            Statement::LabeledStatement(l) => {
                let mut labels = labels;
                labels.push(l.label.name.as_str().to_string());
                self.pending_labels = labels;
                self.stmt(&l.body)
            }
            Statement::BreakStatement(b) => {
                let target = match &b.label {
                    None => self.targets.iter().rev().find(|t| t.unlabeled_break),
                    Some(l) => self
                        .targets
                        .iter()
                        .rev()
                        .find(|t| t.labels.iter().any(|x| x == l.name.as_str())),
                };
                let Some(target) = target else {
                    return unsupported(b.span, "this break target");
                };
                self.complete(
                    Completion::Jump {
                        dest: target.brk.clone(),
                        depth: target.finally_depth,
                    },
                    None,
                );
                Ok(())
            }
            Statement::ContinueStatement(c) => {
                let target = match &c.label {
                    None => self.targets.iter().rev().find(|t| t.cont.is_some()),
                    Some(l) => self
                        .targets
                        .iter()
                        .rev()
                        .find(|t| t.labels.iter().any(|x| x == l.name.as_str())),
                };
                let Some((dest, depth)) = target.and_then(|t| {
                    Some((
                        t.cont.clone()?,
                        t.finally_depth + usize::from(t.close_on_break),
                    ))
                }) else {
                    return unsupported(c.span, "this continue target");
                };
                self.complete(Completion::Jump { dest, depth }, None);
                Ok(())
            }
            Statement::ReturnStatement(r) => {
                if self.idx == 0 && !self.m.is_commonjs() {
                    return unsupported(r.span, "top-level return");
                }
                let v = match &r.argument {
                    Some(e) => self.expr(e)?,
                    None => self.undefined(),
                };
                let function = &self.m.fns[self.idx];
                let v = if r.argument.is_some() && function.is_async() && function.is_generator() {
                    self.await_value(&v)
                } else {
                    v
                };
                self.complete(Completion::Return, Some(&v));
                Ok(())
            }
            Statement::ThrowStatement(t) => self.throw_statement(t),
            Statement::TryStatement(t) => self.try_stmt(t),
            Statement::SwitchStatement(s) => {
                self.reset_eval_result();
                self.switch_stmt(s, labels)
            }
            other => unsupported(other.span(), statement_name(other)),
        }
    }

    fn for_loop(&mut self, f: &ForStatement<'_>, labels: Vec<String>) -> Result<()> {
        if let Some(ForStatementInit::VariableDeclaration(d)) = &f.init
            && d.kind.is_using()
        {
            let asynchronous = d.kind.is_await_using().then_some(d.span);
            return self.with_disposal_scope(vec![d.span.start], asynchronous, |g| {
                g.emit_for_loop(f, labels)
            });
        }
        self.emit_for_loop(f, labels)
    }

    fn emit_for_loop(&mut self, f: &ForStatement<'_>, labels: Vec<String>) -> Result<()> {
        let binary_join = self.binary_loop_guard(f)?;
        let mut iteration_cells = Vec::new();
        match &f.init {
            None => {}
            Some(ForStatementInit::VariableDeclaration(d)) => {
                if d.kind.is_lexical() {
                    for decl in &d.declarations {
                        self.reset_pattern(&decl.id);
                        for id in decl.id.get_binding_identifiers() {
                            let sym = id.symbol_id.get().expect("semantic ran");
                            if d.kind == VariableDeclarationKind::Let
                                && self.m.closures.cells.contains(&sym)
                            {
                                iteration_cells.push(sym);
                            }
                        }
                    }
                }
                self.var_decl(d)?;
            }
            Some(init) => {
                self.expr(init.to_expression())?;
            }
        }
        if f.test
            .as_ref()
            .is_some_and(|test| self.static_condition(test) == Some(false))
        {
            self.flow.discard_span(self.body_id, f.body.span());
            if let Some(update) = &f.update {
                self.flow.discard_span(self.body_id, update.span());
            }
            return Ok(());
        }
        let cond = self.block();
        let body = self.block();
        let update = self.block();
        let exit = self.block();
        // The initializers have their own bindings. Copy those before the
        // first test, then copy the current bindings before each update.
        self.copy_iteration_cells(&iteration_cells);
        self.branch_to_iteration(&cond, &iteration_cells);
        let mut args = Vec::new();
        for &sym in &iteration_cells {
            let arg = self.val();
            args.push(format!("{arg}: !dyn.ref"));
            self.locals.insert(sym, arg);
        }
        let args = if args.is_empty() {
            String::new()
        } else {
            format!("({})", args.join(", "))
        };
        let _ = writeln!(self.body, "  {cond}{args}:");
        self.terminated = false;
        if let Some(test) = &f.test {
            let t = self.expr(test)?;
            let c = self.truthy(&t);
            self.term(format!("cf.cond_br {c}, {body}, {exit}"));
        }
        self.start(&body);
        self.loop_body(labels, &exit, &update, &f.body)?;
        self.start(&update);
        self.copy_iteration_cells(&iteration_cells);
        if let Some(u) = &f.update {
            self.expr(u)?;
        }
        self.branch_to_iteration(&cond, &iteration_cells);
        self.start(&exit);
        if let Some(join) = binary_join {
            self.jump(&join);
            self.start(&join);
        }
        Ok(())
    }

    fn copy_iteration_cells(&mut self, cells: &[SymbolId]) {
        for &sym in cells {
            let v = self.load_binding(sym);
            self.open_cell(sym, &v);
        }
    }

    fn branch_to_iteration(&mut self, dest: &str, cells: &[SymbolId]) {
        let mut args = String::new();
        if !cells.is_empty() {
            let values: Vec<_> = cells.iter().map(|sym| self.locals[sym].as_str()).collect();
            let types = vec!["!dyn.ref"; cells.len()].join(", ");
            args = format!("({} : {types})", values.join(", "));
        }
        self.term(format!("cf.br {dest}{args}"));
    }

    pub(super) fn loop_body(
        &mut self,
        labels: Vec<String>,
        exit: &str,
        cont: &str,
        body: &Statement<'_>,
    ) -> Result<()> {
        self.targets.push(LoopTarget {
            labels,
            brk: exit.into(),
            cont: Some(cont.into()),
            unlabeled_break: true,
            finally_depth: self.finalizers.len(),
            close_on_break: false,
        });
        self.stmt(body)?;
        self.targets.pop();
        Ok(())
    }

    pub(super) fn var_decl(&mut self, d: &VariableDeclaration<'_>) -> Result<()> {
        let disposal = self.uses_disposal(d)?;
        for decl in &d.declarations {
            match &decl.init {
                Some(init) => {
                    let v = if let BindingPattern::BindingIdentifier(id) = &decl.id {
                        if let Some(value) =
                            id.symbol_id.get().and_then(|s| self.m.module_image.get(&s))
                        {
                            self.with_span(init.span(), |g| {
                                g.op(format!(
                                    "{} {}",
                                    dyn_op_name!(ImageString),
                                    mlir_str(value.as_bytes())
                                ))
                            })
                        } else {
                            self.named_expr(init, id.name.as_str())?
                        }
                    } else {
                        self.expr(init)?
                    };
                    if disposal {
                        self.register_disposable(&v, d.kind == VariableDeclarationKind::AwaitUsing);
                    }
                    self.bind_pattern(&decl.id, &v, PatternOrigin::Expression(init))?;
                }
                None if d.kind == VariableDeclarationKind::Let => {
                    let u = self.undefined();
                    self.bind_pattern(&decl.id, &u, PatternOrigin::Nested)?;
                }
                None => {}
            }
        }
        Ok(())
    }
}

fn statement_name(s: &Statement<'_>) -> &'static str {
    match s {
        Statement::ForInStatement(_) => "for-in loops",
        Statement::SwitchStatement(_) => "switch statements",
        Statement::ThrowStatement(_) => "throw",
        Statement::TryStatement(_) => "try/catch",
        Statement::WithStatement(_) => "with",
        Statement::ClassDeclaration(_) => "classes",
        Statement::ImportDeclaration(_) | Statement::ExportNamedDeclaration(_) => "modules",
        _ => "this statement",
    }
}
