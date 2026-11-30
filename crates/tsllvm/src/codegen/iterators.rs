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
                let label = mlir_str(
                    format!(
                        "@call {}",
                        pattern_diagnostics::expression_label(&spread.argument)
                    )
                    .as_bytes(),
                );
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
        } else if let Expression::ChainExpression(chain) = callee {
            self.chain_call_target(chain)?
        } else {
            (self.expr(callee)?, self.undefined())
        };
        self.call_spread_target(call, callee, &function, &receiver)
    }

    pub(super) fn call_spread_target(
        &mut self,
        call: &CallExpression<'_>,
        callee: &Expression<'_>,
        function: &str,
        receiver: &str,
    ) -> Result<String> {
        let list = self.spread_arguments(&call.arguments)?;
        if let Some(value) = self.call_dynamic_spread(
            callee,
            function,
            Some(receiver),
            &call.arguments,
            &list,
            call.span,
        )? {
            return Ok(value);
        }
        Ok(self.invoke_spread(callee, function, Some(receiver), &list, call.span))
    }

    pub(super) fn invoke_spread(
        &mut self,
        callee: &Expression<'_>,
        value: &str,
        receiver: Option<&str>,
        list: &str,
        span: Span,
    ) -> String {
        let label = self.callee_label(callee);
        let result = if let Some(receiver) = receiver {
            self.op(format!(
                "dyn.invoke_spread {value}, {receiver}, {list}, {label}"
            ))
        } else {
            let result = self.op(format!("dyn.construct_spread {value}, {list}, {label}"));
            self.flow.new_object(self.value_flow(&result));
            self.flow
                .seed_builtin_exception(self.body_id, self.handlers.last().cloned());
            result
        };
        self.check_call(&result, None, value, None, span);
        result
    }

    pub(super) fn iterator_open(&mut self, source: &str, message: &str) -> String {
        let function = &self.m.fns[self.idx];
        let persistent = function.is_generator() || function.is_async();
        let record = self.op(format!(
            "dyn.iterator.open {source}, {message}, {persistent}"
        ));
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

    pub(super) fn for_of(&mut self, node: &ForOfStatement<'_>, labels: Vec<String>) -> Result<()> {
        if node.r#await && !self.allows_await() {
            return unsupported(node.span, "top-level for await-of");
        }
        let mut asynchronous_disposal = None;
        let declaration = if let ForStatementLeft::VariableDeclaration(d) = &node.left {
            if d.kind == VariableDeclarationKind::AwaitUsing {
                if !self.m.fns[self.idx].is_async() {
                    return unsupported(d.span, "top-level `await using` in for-of");
                }
                asynchronous_disposal = Some(d.span);
            }
            let pattern = &d.declarations[0].id;
            let lexical = d.kind != VariableDeclarationKind::Var;
            if lexical {
                self.reset_pattern(pattern);
            }
            Some((pattern, lexical, d.kind.is_using()))
        } else {
            None
        };
        let exit = self.block();
        let disposal = declaration.is_some_and(|(_, _, using)| using);
        let fused = if node.r#await || disposal {
            None
        } else {
            self.fuse_for_of(node, &exit)?
        };
        let source = if let Some(source) = fused {
            source
        } else {
            self.expr(&node.right)?
        };
        let record = if node.r#await {
            let label = pattern_diagnostics::expression_label(&node.right);
            self.async_iterator_open(&source, &format!("{label} is not async iterable"))
        } else {
            let message = pattern_diagnostics::iterator_expression_message(&node.right);
            self.iterator_open(&source, &message)
        };
        let next = self.block();
        let body = self.block();
        self.start(&next);
        let async_site = node.r#await.then(|| match &node.left {
            ForStatementLeft::VariableDeclaration(declaration) => {
                declaration.declarations[0].id.span()
            }
            target => target.span(),
        });
        let result = if let Some(span) = async_site {
            self.async_iterator_next(&record, span)
        } else {
            self.iterator_step(&record, true)
        };
        let done = if node.r#await {
            let key = self.string(b"done");
            self.object_get(&result, &key, node.span)
        } else {
            self.op(format!("dyn.iterator.done {record}"))
        };
        let done = self.truthy(&done);
        self.term(format!("cf.cond_br {done}, {exit}, {body}"));
        self.start(&body);
        let value = if node.r#await {
            let key = self.string(b"value");
            self.object_get(&result, &key, node.span)
        } else {
            result
        };

        let depth = self.finalizers.len();
        let unwind = self.begin_cleanup();
        self.targets.push(LoopTarget {
            labels,
            brk: exit.clone(),
            cont: Some(next.clone()),
            unlabeled_break: true,
            finally_depth: depth,
            close_on_break: true,
        });
        let emit_iteration = |g: &mut Self| {
            if let Some((pattern, lexical, _)) = declaration {
                if lexical {
                    g.reset_pattern(pattern);
                }
                if disposal {
                    g.register_disposable(&value, asynchronous_disposal.is_some());
                }
                g.bind_pattern(pattern, &value, PatternOrigin::Iteration)?;
            } else {
                g.assign_target(
                    node.left.to_assignment_target(),
                    &value,
                    PatternOrigin::Iteration,
                )?;
            }
            g.stmt(&node.body)
        };
        if disposal {
            self.with_disposal_scope(Vec::new(), asynchronous_disposal, emit_iteration)?;
        } else {
            emit_iteration(self)?;
        }
        self.targets.pop();
        self.jump(&next);
        self.end_iterator_cleanup(&unwind, &record, async_site);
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
        let unwind = self.begin_cleanup();
        visit(self, &record)?;
        let exit = self.block();
        self.complete(
            Completion::Jump {
                dest: exit.clone(),
                depth: self.finalizers.len() - 1,
            },
            None,
        );
        self.end_iterator_cleanup(&unwind, &record, None);
        self.start(&exit);
        Ok(())
    }
}
