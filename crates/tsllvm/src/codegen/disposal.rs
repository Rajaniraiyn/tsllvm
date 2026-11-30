use super::*;

pub(super) struct Scope {
    stack: String,
    declarations: Vec<u32>,
}

impl FnGen<'_, '_, '_> {
    pub(super) fn uses_disposal(&self, declaration: &VariableDeclaration<'_>) -> Result<bool> {
        match declaration.kind {
            VariableDeclarationKind::AwaitUsing => {
                unsupported(declaration.span, "`await using` declarations")
            }
            VariableDeclarationKind::Using => {
                if let Some(scope) = &self.disposal
                    && scope.declarations.contains(&declaration.span.start)
                {
                    Ok(true)
                } else {
                    unsupported(declaration.span, "`using` in this declaration context")
                }
            }
            _ => Ok(false),
        }
    }

    pub(super) fn register_disposable(&mut self, value: &str) {
        let stack = &self.disposal.as_ref().expect("active disposal scope").stack;
        self.checked_object_op(format!("dyn.disposal.add {stack}, {value}"));
    }

    pub(super) fn emit_resource_scoped_statements(
        &mut self,
        stmts: &[Statement<'_>],
    ) -> Result<()> {
        let declarations: Vec<_> = stmts
            .iter()
            .filter_map(|stmt| match stmt {
                Statement::VariableDeclaration(d) if d.kind == VariableDeclarationKind::Using => {
                    Some(d.span.start)
                }
                _ => None,
            })
            .collect();
        if declarations.is_empty() {
            return self.emit_stmts(stmts);
        }
        self.with_disposal_scope(declarations, |g| g.emit_stmts(stmts))
    }

    pub(super) fn with_disposal_scope(
        &mut self,
        declarations: Vec<u32>,
        emit: impl FnOnce(&mut Self) -> Result<()>,
    ) -> Result<()> {
        let function = &self.m.fns[self.idx];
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
        self.end_disposal_cleanup(&unwind, &stack, persistent);
        self.start(&exit);
        Ok(())
    }
}
