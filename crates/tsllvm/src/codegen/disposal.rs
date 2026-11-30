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
            "dyn.disposal.add_async"
        } else {
            "dyn.disposal.add"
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
        let stack = self.op(format!("dyn.disposal.open {persistent}"));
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
            "dyn.disposal.begin_async {stack}, {pending}, {has_pending}"
        ));
        let step = self.block();
        let normal = self.op("arith.constant 0 : i64".into());
        let undefined = self.undefined();
        self.term(format!(
            "cf.br {step}({normal}, {undefined} : i64, !dyn.value)"
        ));
        let (kind, input) = self.resume_block(&step);
        let next = self.checked_object_op(format!("dyn.disposal.advance {state}, {kind}, {input}"));
        let finished = self.op(format!("dyn.disposal.done {next}"));
        let finished = self.truthy(&finished);
        let exit = self.block();
        let suspend = self.block();
        self.term(format!("cf.cond_br {finished}, {exit}, {suspend}"));
        self.start(&suspend);
        self.term(format!("dyn.await {next}, {step}"));
        self.start(&exit);
    }
}
