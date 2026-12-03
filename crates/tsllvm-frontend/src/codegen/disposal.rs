use super::*;

pub(super) struct Scope {
    stack: String,
    declarations: Vec<u32>,
}

impl FnGen<'_, '_, '_> {
    pub(super) fn uses_disposal(&self, declaration: &VariableDeclaration<'_>) -> Result<bool> {
        let syntax = match declaration.kind {
            VariableDeclarationKind::AwaitUsing => "`await using`",
            VariableDeclarationKind::Using => "`using`",
            _ => return Ok(false),
        };
        if let Some(scope) = &self.disposal
            && scope.declarations.contains(&declaration.span.start)
        {
            Ok(true)
        } else {
            unsupported(
                declaration.span,
                &format!("{syntax} in this declaration context"),
            )
        }
    }

    pub(super) fn register_disposable(&mut self, value: &str, asynchronous: bool) {
        let stack = &self.disposal.as_ref().expect("active disposal scope").stack;
        let op = if asynchronous {
            dyn_op_name!(DisposalAddAsync)
        } else {
            dyn_op_name!(DisposalAdd)
        };
        self.checked_object_op(format!("{op} {stack}, {value}"));
    }

    pub(super) fn emit_resource_scoped_statements(
        &mut self,
        stmts: &[Statement<'_>],
    ) -> Result<()> {
        let mut asynchronous = None;
        let declarations: Vec<_> = stmts
            .iter()
            .filter_map(|stmt| match stmt {
                Statement::VariableDeclaration(d) if d.kind == VariableDeclarationKind::Using => {
                    Some(d.span.start)
                }
                Statement::VariableDeclaration(d)
                    if d.kind == VariableDeclarationKind::AwaitUsing =>
                {
                    asynchronous.get_or_insert(d.span);
                    Some(d.span.start)
                }
                _ => None,
            })
            .collect();
        if declarations.is_empty() {
            return self.emit_stmts(stmts);
        }
        self.with_disposal_scope(declarations, asynchronous, |g| g.emit_stmts(stmts))
    }

    pub(super) fn with_disposal_scope(
        &mut self,
        declarations: Vec<u32>,
        asynchronous: Option<Span>,
        emit: impl FnOnce(&mut Self) -> Result<()>,
    ) -> Result<()> {
        let function = &self.m.fns[self.idx];
        if let Some(span) = asynchronous
            && !function.is_async()
        {
            return unsupported(span, "top-level `await using` declarations");
        }
        let persistent =
            function.is_async() || function.is_generator() || self.m.async_module_body(self.idx);
        let stack = self.op(format!(
            "{dyn_op_disposal_open} {persistent}",
            dyn_op_disposal_open = crate::dyn_ops::DynOp::DisposalOpen
        ));
        let exit = self.block();
        let depth = self.finalizers.len();
        let unwind = self.begin_cleanup();
        let previous = self.disposal.replace(Scope {
            stack: stack.clone(),
            declarations,
        });
        emit(self)?;
        self.disposal = previous;
        if !self.terminated {
            self.complete(
                Completion::Jump {
                    dest: exit.clone(),
                    depth,
                },
                None,
            );
        }
        self.end_disposal_cleanup(&unwind, &stack, persistent, asynchronous.is_some());
        self.start(&exit);
        Ok(())
    }

    pub(super) fn dispose_async_scope(&mut self, stack: &str, pending: &str, has_pending: bool) {
        let state = self.op(format!(
            "{dyn_op_disposal_begin_async} {stack}, {pending}, {has_pending}",
            dyn_op_disposal_begin_async = crate::dyn_ops::DynOp::DisposalBeginAsync
        ));
        let step = self.block();
        let normal = self.op("arith.constant 0 : i64".into());
        let undefined = self.undefined();
        self.term(format!(
            "cf.br {step}({normal}, {undefined} : i64, !dyn.value)"
        ));
        let (kind, input) = self.resume_block(&step);
        let next = self.checked_object_op(format!(
            "{dyn_op_disposal_advance} {state}, {kind}, {input}",
            dyn_op_disposal_advance = crate::dyn_ops::DynOp::DisposalAdvance
        ));
        let finished = self.op(format!(
            "{dyn_op_disposal_done} {next}",
            dyn_op_disposal_done = crate::dyn_ops::DynOp::DisposalDone
        ));
        let finished = self.truthy(&finished);
        let exit = self.block();
        let suspend = self.block();
        self.term(format!("cf.cond_br {finished}, {exit}, {suspend}"));
        self.start(&suspend);
        self.term(format!(
            "{dyn_op_await} {next}, {step}",
            dyn_op_await = crate::dyn_ops::DynOp::Await
        ));
        self.start(&exit);
    }
}
