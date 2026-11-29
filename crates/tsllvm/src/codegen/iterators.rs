use super::*;

pub(super) fn has_spread(arguments: &[Argument<'_>]) -> bool {
    arguments
        .iter()
        .any(|arg| matches!(arg, Argument::SpreadElement(_)))
}

impl FnGen<'_, '_, '_> {
    pub(super) fn spread_arguments(&mut self, arguments: &[Argument<'_>]) -> Result<String> {
        let list = self.op("dyn.array.new".into());
        for argument in arguments {
            if let Argument::SpreadElement(spread) = argument {
                let source = self.expr(&spread.argument)?;
                let label = mlir_str(b"@call");
                self.checked_object_op(format!("dyn.array.spread {list}, {source}, {label}"));
            } else {
                let value = self.expr(argument.to_expression())?;
                self.flow
                    .connect(self.value_flow(&value), Flow::ArrayElement);
                self.checked_object_op(format!("dyn.array.append {list}, {value}"));
            }
        }
        Ok(list)
    }

    pub(super) fn call_spread(&mut self, call: &CallExpression<'_>) -> Result<String> {
        let callee = unwrap(&call.callee);
        let (function, receiver) = if let Some(member) = callee.as_member_expression() {
            if let Some(function) = self.linked_member(member)? {
                (function, self.linked_receiver(member)?)
            } else {
                let reference = self.member_reference(member)?;
                (
                    self.get_reference(&reference, member.span()),
                    reference.receiver,
                )
            }
        } else {
            (self.expr(callee)?, self.undefined())
        };
        let list = self.spread_arguments(&call.arguments)?;
        let label = self.callee_label(callee);
        let result = self.op(format!(
            "dyn.invoke_spread {function}, {receiver}, {list}, {label}"
        ));
        self.check_spread_call(&result, &function, call.span);
        Ok(result)
    }

    pub(super) fn iterator_open(&mut self, source: &str, message: &str) -> String {
        let record = self.op(format!("dyn.iterator.open {source}, {message}"));
        let status = self.op("dyn.console.status".into());
        self.check_builtin_exception(&status);
        record
    }

    pub(super) fn iterator_step(&mut self, record: &str, read: bool) -> String {
        let value =
            self.checked_object_op(format!("dyn.iterator.step {record}, {}", u8::from(read)));
        self.flow
            .connect(Flow::ArrayElement, self.value_flow(&value));
        self.flow
            .connect(Flow::Property(b"value".to_vec()), self.value_flow(&value));
        value
    }

    pub(super) fn iterator_collect(&mut self, record: &str) -> String {
        let array = self.checked_object_op(format!("dyn.iterator.collect {record}"));
        self.flow.new_object(self.value_flow(&array));
        self.flow.seed(self.value_flow(&array), Fact::Array);
        array
    }

    pub(super) fn iterator_message(&self, span: Span) -> String {
        let mut text = self.m.source.as_bytes()[span.start as usize..span.end as usize].to_vec();
        text.extend_from_slice(b" is not iterable");
        mlir_str(&text)
    }

    pub(super) fn for_of(&mut self, node: &ForOfStatement<'_>, labels: Vec<String>) -> Result<()> {
        if node.r#await {
            return unsupported(node.span, "for-await-of loops");
        }
        let declaration = if let ForStatementLeft::VariableDeclaration(d) = &node.left {
            if matches!(
                d.kind,
                VariableDeclarationKind::Using | VariableDeclarationKind::AwaitUsing
            ) {
                return unsupported(d.span, "`using` declarations in for-of");
            }
            let pattern = &d.declarations[0].id;
            let lexical = d.kind != VariableDeclarationKind::Var;
            if lexical {
                self.reset_pattern(pattern);
            }
            Some((pattern, lexical))
        } else {
            None
        };
        let source = self.expr(&node.right)?;
        let message = self.iterator_message(unwrap(&node.right).span());
        let record = self.iterator_open(&source, &message);
        let next = self.block();
        let body = self.block();
        let exit = self.block();
        self.start(&next);
        let value = self.iterator_step(&record, true);
        let done = self.op(format!("dyn.iterator.done {record}"));
        let done = self.truthy(&done);
        self.term(format!("cf.cond_br {done}, {exit}, {body}"));
        self.start(&body);

        let depth = self.finalizers.len();
        let unwind = self.begin_iterator_cleanup();
        self.targets.push(LoopTarget {
            labels,
            brk: exit.clone(),
            cont: Some(next.clone()),
            unlabeled_break: true,
            finally_depth: depth,
            close_on_break: true,
        });
        if let Some((pattern, lexical)) = declaration {
            if lexical {
                self.reset_pattern(pattern);
            }
            self.bind_pattern(
                pattern,
                &value,
                "destructuring for-of bindings",
                PatternOrigin::Iteration,
            )?;
        } else {
            self.assign_target(
                node.left.to_assignment_target(),
                &value,
                PatternOrigin::Iteration,
            )?;
        }
        self.stmt(&node.body)?;
        self.targets.pop();
        self.jump(&next);
        self.end_iterator_cleanup(&unwind, &record);
        self.start(&exit);
        Ok(())
    }

    pub(super) fn with_pattern_iterator(
        &mut self,
        source: &str,
        origin: PatternOrigin<'_, '_>,
        visit: impl FnOnce(&mut Self, &str) -> Result<()>,
    ) -> Result<()> {
        let message = origin.iterator_message();
        let record = self.iterator_open(source, &message);
        let unwind = self.begin_iterator_cleanup();
        visit(self, &record)?;
        let exit = self.block();
        self.complete(
            Completion::Jump {
                dest: exit.clone(),
                depth: self.finalizers.len() - 1,
            },
            None,
        );
        self.end_iterator_cleanup(&unwind, &record);
        self.start(&exit);
        Ok(())
    }
}
