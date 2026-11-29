use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn switch_stmt(
        &mut self,
        statement: &SwitchStatement<'_>,
        labels: Vec<String>,
    ) -> Result<()> {
        let discriminant = self.expr(&statement.discriminant)?;
        for case in &statement.cases {
            self.enter_lexicals(&case.consequent);
        }
        for case in &statement.cases {
            self.hoist_functions(&case.consequent);
        }

        let exit = self.block();
        let bodies: Vec<_> = statement.cases.iter().map(|_| self.block()).collect();
        let mut fallback = &exit;
        // Search all non-default clauses in source order. Once a case matches,
        // control goes straight to its body and skips every remaining test.
        for (case, body) in statement.cases.iter().zip(&bodies) {
            if let Some(test) = &case.test {
                let candidate = self.expr(test)?;
                let equal = self.binary("seq", &discriminant, &candidate);
                let matched = self.truthy(&equal);
                let next = self.block();
                self.term(format!("cf.cond_br {matched}, {body}, {next}"));
                self.start(&next);
            } else {
                fallback = body;
            }
        }
        self.jump(fallback);

        self.targets.push(LoopTarget {
            labels,
            brk: exit.clone(),
            cont: None,
            unlabeled_break: true,
            finally_depth: self.finalizers.len(),
            close_on_break: false,
        });
        for (case, body) in statement.cases.iter().zip(&bodies) {
            self.start(body);
            self.emit_stmts(&case.consequent)?;
        }
        self.targets.pop();
        self.start(&exit);
        Ok(())
    }
}
