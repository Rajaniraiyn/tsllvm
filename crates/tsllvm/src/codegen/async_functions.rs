//! Async entry points share generator frame splitting and completion delivery.
use oxc_ast_visit::{Visit, walk};

use super::*;

impl FnInfo<'_> {
    pub(super) fn is_async(&self) -> bool {
        match self.node {
            FunctionNode::Ordinary(f) => f.r#async,
            FunctionNode::Arrow(f) => f.r#async,
            _ => false,
        }
    }
}

pub(super) fn async_global(name: &str) -> bool {
    matches!(
        name,
        "Promise"
            | "AggregateError"
            | "queueMicrotask"
            | "setTimeout"
            | "setInterval"
            | "setImmediate"
            | "clearTimeout"
            | "clearInterval"
            | "clearImmediate"
            | "process"
    )
}

pub(super) fn needs_dispatcher(program: &Program<'_>, scoping: &Scoping) -> bool {
    struct UsesAsync<'s> {
        found: bool,
        scoping: &'s Scoping,
    }

    impl<'a> Visit<'a> for UsesAsync<'_> {
        fn visit_function(&mut self, node: &Function<'a>, flags: oxc_syntax::scope::ScopeFlags) {
            self.found |= node.r#async;
            walk::walk_function(self, node, flags);
        }

        fn visit_arrow_function_expression(&mut self, node: &ArrowFunctionExpression<'a>) {
            self.found |= node.r#async;
            walk::walk_arrow_function_expression(self, node);
        }

        fn visit_import_expression(&mut self, _: &ImportExpression<'a>) {
            self.found = true;
        }

        fn visit_identifier_reference(&mut self, node: &IdentifierReference<'a>) {
            let unbound = node
                .reference_id
                .get()
                .is_some_and(|id| self.scoping.get_reference(id).symbol_id().is_none());
            let name = node.name.as_str();
            self.found |=
                unbound && (async_global(name) || matches!(name, "global" | "globalThis"));
        }
    }

    let mut visitor = UsesAsync {
        found: false,
        scoping,
    };
    visitor.visit_program(program);
    visitor.found
}

impl FnGen<'_, '_, '_> {
    pub(super) fn async_start(&mut self) {
        let body = self.block();
        self.term(format!("dyn.async.start {body}"));
        self.start(&body);
    }

    pub(super) fn await_expression(&mut self, node: &AwaitExpression<'_>) -> Result<String> {
        if !self.m.fns[self.idx].is_async() {
            return unsupported(node.span, "top-level await");
        }
        let value = self.expr(&node.argument)?;
        Ok(self.await_value(&value))
    }

    pub(super) fn await_value(&mut self, value: &str) -> String {
        let prepared = self.checked_object_op(format!("dyn.await.prepare {value}"));
        let resume = self.block();
        self.term(format!("dyn.await {prepared}, {resume}"));
        let (kind, input) = self.resume_block(&resume);
        let thrown = self.resume_kind(&kind, 2);
        let reject = self.block();
        let next = self.block();
        self.term(format!("cf.cond_br {thrown}, {reject}, {next}"));
        self.start(&reject);
        self.complete(Completion::Throw, Some(&input));
        self.start(&next);
        input
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn async_iterator_open(&mut self, source: &str) -> String {
        let record = self.op(format!("dyn.async_iterator.open {source}"));
        let status = self.op("dyn.console.status".into());
        self.check_builtin_exception(&status);
        record
    }

    pub(super) fn async_iterator_next(&mut self, record: &str) -> String {
        let promise = self.checked_object_op(format!("dyn.async_iterator.next {record}"));
        let result = self.await_value(&promise);
        self.checked_object_op(format!("dyn.async_iterator.result {result}"))
    }

    pub(super) fn close_async_iterator(&mut self, record: &str, already_throwing: bool) {
        let suppress = already_throwing.then(|| self.block());
        if let Some(suppress) = &suppress {
            self.handlers.push(suppress.clone());
        }
        let result = self.checked_object_op(format!("dyn.async_iterator.close {record}"));
        let needed = self.op(format!("dyn.async_iterator.close_needed {record}"));
        let needed = self.truthy(&needed);
        let wait = self.block();
        let done = self.block();
        self.term(format!("cf.cond_br {needed}, {wait}, {done}"));
        self.start(&wait);
        let result = self.await_value(&result);
        self.checked_object_op(format!("dyn.async_iterator.result {result}"));
        self.jump(&done);
        if let Some(suppress) = suppress {
            self.handlers.pop();
            self.take_exception(&suppress);
            self.jump(&done);
        }
        self.start(&done);
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn async_yield_delegate(&mut self, value: &str, span: Span) -> String {
        let record = self.async_iterator_open(value);
        let step = self.block();
        let normal = self.op("arith.constant 0 : i64".into());
        let undefined = self.undefined();
        self.term(format!(
            "cf.br {step}({normal}, {undefined} : i64, !dyn.value)"
        ));
        let (kind, input) = self.resume_block(&step);
        let result = self.checked_object_op(format!(
            "dyn.async_iterator.delegate {record}, {kind}, {input}"
        ));
        let action = self.op(format!("dyn.async_iterator.delegate_action {record}"));
        let missing_return = self.resume_kind(&action, 1);
        let return_block = self.block();
        let dispatch = self.block();
        self.term(format!(
            "cf.cond_br {missing_return}, {return_block}, {dispatch}"
        ));
        self.start(&return_block);
        let value = self.await_value(&input);
        self.complete(Completion::Return, Some(&value));

        self.start(&dispatch);
        let missing_throw = self.resume_kind(&action, 2);
        let close = self.block();
        let await_result = self.block();
        self.term(format!(
            "cf.cond_br {missing_throw}, {close}, {await_result}"
        ));
        self.start(&close);
        self.close_async_iterator(&record, false);
        self.throw_error(
            "TypeError",
            "The iterator does not provide a 'throw' method.",
        );

        self.start(&await_result);
        let result = self.await_value(&result);
        let result = self.checked_object_op(format!("dyn.async_iterator.result {result}"));
        let key = self.string(b"done");
        let done = self.object_get(&result, &key, span);
        let done = self.truthy(&done);
        let key = self.string(b"value");
        let value = self.object_get(&result, &key, span);
        let finished = self.block();
        let forward = self.block();
        self.term(format!("cf.cond_br {done}, {finished}, {forward}"));
        self.start(&forward);
        let (resumption, sent) = self.suspend(&value, false);
        let returning = self.resume_kind(&resumption, 1);
        let send_return = self.block();
        let send_other = self.block();
        self.term(format!(
            "cf.cond_br {returning}, {send_return}, {send_other}"
        ));
        self.start(&send_return);
        // An awaited rejection is delivered to the delegated throw method.
        let prepared = self.op(format!("dyn.await.prepare {sent}"));
        let failed = self.op(format!("dyn.is_exception {prepared}"));
        let setup_throw = self.block();
        let await_return = self.block();
        self.term(format!(
            "cf.cond_br {failed}, {setup_throw}, {await_return}"
        ));
        self.start(&setup_throw);
        let exception = self.op("dyn.take_exception".into());
        let thrown = self.op("arith.constant 2 : i64".into());
        self.term(format!(
            "cf.br {step}({thrown}, {exception} : i64, !dyn.value)"
        ));
        self.start(&await_return);
        let ready = self.block();
        self.term(format!("dyn.await {prepared}, {ready}"));
        let (delivery, payload) = self.resume_block(&ready);
        let rejected = self.resume_kind(&delivery, 2);
        let preserved = self.op(format!(
            "arith.select {rejected}, {delivery}, {resumption} : i64"
        ));
        self.term(format!(
            "cf.br {step}({preserved}, {payload} : i64, !dyn.value)"
        ));
        self.start(&send_other);
        self.term(format!(
            "cf.br {step}({resumption}, {sent} : i64, !dyn.value)"
        ));

        self.start(&finished);
        let returning = self.resume_kind(&kind, 1);
        let returned = self.block();
        let done = self.block();
        self.term(format!("cf.cond_br {returning}, {returned}, {done}"));
        self.start(&returned);
        self.complete(Completion::Return, Some(&value));
        self.start(&done);
        value
    }
}
