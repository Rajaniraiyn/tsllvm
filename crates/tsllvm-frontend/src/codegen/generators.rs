use super::*;

impl FnInfo<'_> {
    pub(super) fn is_generator(&self) -> bool {
        matches!(self.node, FunctionNode::Ordinary(function) if function.generator)
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn generator_start(&mut self) {
        let body = self.block();
        let op = if self.m.fns[self.idx].is_async() {
            dyn_op_name!(AsyncGeneratorStart)
        } else {
            dyn_op_name!(GeneratorStart)
        };
        self.term(format!("{op} %self, {body}"));
        // Parameter initialization executes on call. Its failures return to
        // that caller, before the body has acquired a resumable frame.
        self.emit_exception_exit();
        self.start(&body);
    }

    pub(super) fn yield_expression(&mut self, node: &YieldExpression<'_>) -> Result<String> {
        let value = if let Some(argument) = &node.argument {
            self.expr(argument)?
        } else {
            self.undefined()
        };
        let asynchronous = self.m.fns[self.idx].is_async();
        if node.delegate {
            if asynchronous {
                return Ok(self.async_yield_delegate(&value, node.span));
            }
            return self.yield_delegate(&value, node.span);
        }
        let value = if asynchronous {
            self.await_value(&value)
        } else {
            value
        };
        let (kind, input) = self.suspend(&value, false);
        let returned = self.resume_kind(&kind, 1);
        let return_block = self.block();
        let dispatch = self.block();
        self.term(format!("cf.cond_br {returned}, {return_block}, {dispatch}"));
        self.start(&return_block);
        let returned = if asynchronous {
            self.await_value(&input)
        } else {
            input.clone()
        };
        self.complete(Completion::Return, Some(&returned));

        self.start(&dispatch);
        let thrown = self.resume_kind(&kind, 2);
        let throw_block = self.block();
        let next = self.block();
        self.term(format!("cf.cond_br {thrown}, {throw_block}, {next}"));
        self.start(&throw_block);
        self.complete(Completion::Throw, Some(&input));
        self.start(&next);
        Ok(input)
    }

    pub(super) fn suspend(&mut self, value: &str, delegate: bool) -> (String, String) {
        let resume = self.block();
        self.term(format!(
            "{dyn_op_suspend} {value}, {}, {resume}",
            u8::from(delegate),
            dyn_op_suspend = crate::dyn_ops::DynOp::Suspend
        ));
        self.resume_block(&resume)
    }

    pub(super) fn resume_block(&mut self, block: &str) -> (String, String) {
        let kind = self.val();
        let input = self.val();
        self.start(&format!("{block}({kind}: i64, {input}: !dyn.value)"));
        (kind, input)
    }

    pub(super) fn resume_kind(&mut self, kind: &str, expected: u8) -> String {
        let code = self.op(format!("arith.constant {expected} : i64"));
        self.op(format!("arith.cmpi eq, {kind}, {code} : i64"))
    }

    fn yield_delegate(&mut self, value: &str, span: Span) -> Result<String> {
        let record = self.iterator_open(value, &mlir_str(b"@yield"));
        let step = self.block();
        let next_kind = self.op("arith.constant 0 : i64".into());
        let undefined = self.undefined();
        self.term(format!(
            "cf.br {step}({next_kind}, {undefined} : i64, !dyn.value)"
        ));
        let (kind, input) = self.resume_block(&step);
        let result = self.checked_object_op(format!(
            "{dyn_op_delegate_step} {record}, {kind}, {input}",
            dyn_op_delegate_step = crate::dyn_ops::DynOp::DelegateStep
        ));
        let done = self.op(format!(
            "{dyn_op_iterator_done} {record}",
            dyn_op_iterator_done = crate::dyn_ops::DynOp::IteratorDone
        ));
        let done = self.truthy(&done);
        let finished = self.block();
        let forward = self.block();
        self.term(format!("cf.cond_br {done}, {finished}, {forward}"));

        self.start(&forward);
        let (kind_in, value_in) = self.suspend(&result, true);
        self.term(format!(
            "cf.br {step}({kind_in}, {value_in} : i64, !dyn.value)"
        ));

        self.start(&finished);
        let key = self.string(b"value");
        let result = self.object_get(&result, &key, span);
        let returned = self.resume_kind(&kind, 1);
        let return_block = self.block();
        let next = self.block();
        self.term(format!("cf.cond_br {returned}, {return_block}, {next}"));
        self.start(&return_block);
        self.complete(Completion::Return, Some(&result));
        self.start(&next);
        Ok(result)
    }
}
