//! Async entry points share generator frame splitting and completion delivery.
use oxc_ast_visit::{Visit, walk};

use super::*;
use crate::intrinsic_registry::async_global;

impl FnInfo<'_> {
    pub(super) fn is_async(&self) -> bool {
        match self.node {
            FunctionNode::Ordinary(f) => f.r#async,
            FunctionNode::Arrow(f) => f.r#async,
            _ => false,
        }
    }
}

pub(super) fn needs_dispatcher(program: &Program<'_>, scoping: &Scoping) -> bool {
    struct UsesAsync<'s> {
        found: bool,
        scoping: &'s Scoping,
    }

    impl UsesAsync<'_> {
        fn unbound(&self, id: &IdentifierReference<'_>) -> bool {
            id.reference_id
                .get()
                .is_some_and(|id| self.scoping.get_reference(id).symbol_id().is_none())
        }

        fn realm(&self, value: &Expression<'_>) -> bool {
            matches!(unwrap(value), Expression::Identifier(id)
                if matches!(id.name.as_str(), "global" | "globalThis") && self.unbound(id))
        }

        fn observe_property(&mut self, object: &Expression<'_>, name: &str) -> bool {
            self.found |= async_global(name);
            // A direct lookup of another known key cannot expose the global
            // object. Passing the realm or an unknown key remains conservative.
            self.realm(object) && !matches!(name, "global" | "globalThis")
        }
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

        fn visit_static_member_expression(&mut self, node: &StaticMemberExpression<'a>) {
            if !self.observe_property(&node.object, node.property.name.as_str()) {
                walk::walk_static_member_expression(self, node);
            }
        }

        fn visit_computed_member_expression(&mut self, node: &ComputedMemberExpression<'a>) {
            if let Expression::StringLiteral(key) = unwrap(&node.expression)
                && key
                    .value
                    .as_str()
                    .is_some_and(|name| self.observe_property(&node.object, name))
            {
                return;
            }
            walk::walk_computed_member_expression(self, node);
        }

        fn visit_identifier_reference(&mut self, node: &IdentifierReference<'a>) {
            let name = node.name.as_str();
            self.found |= self.unbound(node)
                && (async_global(name) || matches!(name, "global" | "globalThis" | "Function"));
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
        self.term(format!(
            "{dyn_op_async_start} {body}",
            dyn_op_async_start = crate::dyn_ops::DynOp::AsyncStart
        ));
        self.start(&body);
    }

    pub(super) fn await_expression(&mut self, node: &AwaitExpression<'_>) -> Result<String> {
        if !self.allows_await() {
            return unsupported(node.span, "top-level await");
        }
        if let Some(prepared) = self.private_await(&node.argument)? {
            self.module_await_location(node.span);
            return Ok(self.await_prepared(&prepared, Some(node.span)));
        }
        let value = self.expr(&node.argument)?;
        Ok(self.await_value_at(&value, Some(node.span)))
    }

    pub(super) fn await_value(&mut self, value: &str) -> String {
        self.await_value_at(value, None)
    }

    fn await_value_at(&mut self, value: &str, span: Option<Span>) -> String {
        let prepared = self.checked_object_op(format!(
            "{dyn_op_await_prepare} {value}",
            dyn_op_await_prepare = crate::dyn_ops::DynOp::AwaitPrepare
        ));
        if let Some(span) = span {
            self.module_await_location(span);
        }
        self.await_prepared(&prepared, span)
    }

    fn await_prepared(&mut self, prepared: &str, span: Option<Span>) -> String {
        let resume = self.block();
        let site = span
            .filter(|_| !self.m.fns[self.idx].is_generator())
            .and_then(|span| self.stack_site(span, stack_sites::FrameKind::Async))
            .map_or_else(String::new, |site| format!(" at {site}"));
        self.term(format!(
            "{dyn_op_await} {prepared}, {resume}{site}",
            dyn_op_await = crate::dyn_ops::DynOp::Await
        ));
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

// A zero-argument direct call returning a literal has an unobservable prefix.
// Keep its continuation in the ordinary queue so competing jobs still see the
// same enqueue position. A prototype mutation can observe the Promise during
// Await's constructor lookup and must use the ordinary materialized call.
impl FnGen<'_, '_, '_> {
    fn private_await(&mut self, expression: &Expression<'_>) -> Result<Option<String>> {
        let Expression::CallExpression(call) = unwrap(expression) else {
            return Ok(None);
        };
        if call.optional || !call.arguments.is_empty() {
            return Ok(None);
        }
        let Expression::Identifier(id) = unwrap(&call.callee) else {
            return Ok(None);
        };
        let Some(target) = self.symbol(id).and_then(|sym| self.direct_declaration(sym)) else {
            return Ok(None);
        };
        let function = &self.m.fns[target];
        let FunctionNode::Ordinary(node) = function.node else {
            return Ok(None);
        };
        if !node.r#async
            || !node.params.items.is_empty()
            || node.params.rest.is_some()
            || !function.captures.is_empty()
            || function.class.new_target
            || function.takes_receiver()
        {
            return Ok(None);
        }
        let Some([Statement::ReturnStatement(returned)]) =
            node.body.as_ref().map(|body| body.statements.as_slice())
        else {
            return Ok(None);
        };
        let Some(literal) = returned
            .argument
            .as_ref()
            .filter(|value| scalar_literal(value))
        else {
            return Ok(None);
        };

        let pristine = self.op(dyn_op_name!(AwaitPristine).into());
        let condition = self.truthy(&pristine);
        let fast = self.block();
        let generic = self.block();
        let merge = self.block();
        self.term(format!("cf.cond_br {condition}, {fast}, {generic}"));
        self.start(&fast);
        let scalar = self.expr(literal)?;
        self.term(format!("cf.br {merge}({scalar} : !dyn.value)"));
        self.start(&generic);
        let promise = self.call(call)?;
        let prepared = self.checked_object_op(format!(
            "{dyn_op_await_prepare} {promise}",
            dyn_op_await_prepare = crate::dyn_ops::DynOp::AwaitPrepare
        ));
        self.term(format!("cf.br {merge}({prepared} : !dyn.value)"));
        let value = self.val();
        self.start(&format!("{merge}({value}: !dyn.value)"));
        Ok(Some(value))
    }
}

pub(super) fn scalar_literal(value: &Expression<'_>) -> bool {
    matches!(
        unwrap(value),
        Expression::NumericLiteral(_)
            | Expression::StringLiteral(_)
            | Expression::BooleanLiteral(_)
            | Expression::NullLiteral(_)
    )
}

impl FnGen<'_, '_, '_> {
    pub(super) fn async_iterator_open(&mut self, source: &str, message: &str) -> String {
        let message = mlir_str(message.as_bytes());
        let record = self.op(format!(
            "{dyn_op_async_iterator_open} {source}, {message}",
            dyn_op_async_iterator_open = crate::dyn_ops::DynOp::AsyncIteratorOpen
        ));
        let status = self.op(dyn_op_name!(ConsoleStatus).into());
        self.check_builtin_exception(&status);
        record
    }

    pub(super) fn async_iterator_next(&mut self, record: &str, span: Span) -> String {
        let promise = self.checked_object_op(format!(
            "{dyn_op_async_iterator_next} {record}",
            dyn_op_async_iterator_next = crate::dyn_ops::DynOp::AsyncIteratorNext
        ));
        let result = self.await_value_at(&promise, Some(span));
        self.checked_object_op(format!(
            "{dyn_op_async_iterator_result} {result}",
            dyn_op_async_iterator_result = crate::dyn_ops::DynOp::AsyncIteratorResult
        ))
    }

    pub(super) fn close_async_iterator(
        &mut self,
        record: &str,
        already_throwing: bool,
        span: Option<Span>,
    ) {
        let suppress = already_throwing.then(|| self.block());
        if let Some(suppress) = &suppress {
            self.handlers.push(suppress.clone());
        }
        let result = self.checked_object_op(format!(
            "{dyn_op_async_iterator_close} {record}",
            dyn_op_async_iterator_close = crate::dyn_ops::DynOp::AsyncIteratorClose
        ));
        let needed = self.op(format!(
            "{dyn_op_async_iterator_close_needed} {record}",
            dyn_op_async_iterator_close_needed = crate::dyn_ops::DynOp::AsyncIteratorCloseNeeded
        ));
        let needed = self.truthy(&needed);
        let wait = self.block();
        let done = self.block();
        self.term(format!("cf.cond_br {needed}, {wait}, {done}"));
        self.start(&wait);
        let result = self.await_value_at(&result, span);
        self.checked_object_op(format!(
            "{dyn_op_async_iterator_result} {result}",
            dyn_op_async_iterator_result = crate::dyn_ops::DynOp::AsyncIteratorResult
        ));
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
        let record = self.async_iterator_open(value, "");
        let step = self.block();
        let normal = self.op("arith.constant 0 : i64".into());
        let undefined = self.undefined();
        self.term(format!(
            "cf.br {step}({normal}, {undefined} : i64, !dyn.value)"
        ));
        let (kind, input) = self.resume_block(&step);
        let result = self.checked_object_op(format!(
            "{dyn_op_async_delegate} {record}, {kind}, {input}",
            dyn_op_async_delegate = crate::dyn_ops::DynOp::AsyncDelegate
        ));
        let action = self.op(format!(
            "{dyn_op_async_delegate_action} {record}",
            dyn_op_async_delegate_action = crate::dyn_ops::DynOp::AsyncDelegateAction
        ));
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
        self.close_async_iterator(&record, false, None);
        self.throw_error(
            "TypeError",
            "The iterator does not provide a 'throw' method.",
        );

        self.start(&await_result);
        let result = self.await_value(&result);
        let result = self.checked_object_op(format!(
            "{dyn_op_async_iterator_result} {result}",
            dyn_op_async_iterator_result = crate::dyn_ops::DynOp::AsyncIteratorResult
        ));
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
        let prepared = self.op(format!(
            "{dyn_op_await_prepare} {sent}",
            dyn_op_await_prepare = crate::dyn_ops::DynOp::AwaitPrepare
        ));
        let failed = self.op(format!(
            "{dyn_op_is_exception} {prepared}",
            dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
        ));
        let setup_throw = self.block();
        let await_return = self.block();
        self.term(format!(
            "cf.cond_br {failed}, {setup_throw}, {await_return}"
        ));
        self.start(&setup_throw);
        let exception = self.op(dyn_op_name!(TakeException).into());
        let thrown = self.op("arith.constant 2 : i64".into());
        self.term(format!(
            "cf.br {step}({thrown}, {exception} : i64, !dyn.value)"
        ));
        self.start(&await_return);
        let ready = self.block();
        self.term(format!(
            "{dyn_op_await} {prepared}, {ready}",
            dyn_op_await = crate::dyn_ops::DynOp::Await
        ));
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
