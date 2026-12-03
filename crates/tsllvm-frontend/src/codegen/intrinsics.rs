//! Registry-driven native calls with a generic property lookup on guard misses.

use super::*;

use crate::intrinsic_registry::{
    Constructor, ConstructorInput, Intrinsic, Member, console_method, error_global, global_member,
};

enum RegisteredCall<'a> {
    Member(&'a str, &'a str, Member),
    Constructor(&'a str, Constructor),
}

impl FnGen<'_, '_, '_> {
    pub(super) fn check_intrinsic_member(&self, member: &StaticMemberExpression<'_>) -> Result<()> {
        let name = member.property.name.as_str();
        if let Expression::Identifier(owner) = unwrap(&member.object)
            && self.symbol(owner).is_none()
            && self.script_global(owner).is_none()
        {
            match (owner.name.as_str(), name) {
                ("console", _) if console_method(name).is_none() => {
                    return unsupported(member.span, &format!("console.{name}"));
                }
                ("process", "stdin") => {
                    return unsupported(member.span, &format!("process.{name}"));
                }
                _ => {}
            }
        }
        Ok(())
    }

    pub(super) fn realm_get(&mut self, name: &str, allow_missing: bool) -> String {
        let value = self.checked_object_op(format!(
            "{dyn_op_realm_get} {}, {}",
            mlir_str(name.as_bytes()),
            u8::from(allow_missing),
            dyn_op_realm_get = crate::dyn_ops::DynOp::RealmGet
        ));
        let fact = match name {
            "BigInt" => Fact::BigIntConstructor,
            "TextDecoder" => Fact::TextDecoderConstructor,
            "globalThis" | "global" => Fact::RealmGlobal,
            name if error_global(name) => Fact::ErrorConstructor,
            _ => return value,
        };
        self.flow.seed(self.value_flow(&value), fact);
        value
    }

    pub(super) fn realm_global(&mut self) -> String {
        let value = self.op(dyn_op_name!(RealmGlobal).into());
        self.flow.seed(self.value_flow(&value), Fact::RealmGlobal);
        value
    }

    pub(super) fn call_registered(&mut self, call: &CallExpression<'_>) -> Result<Option<String>> {
        let callee = unwrap(&call.callee);
        let base = callee
            .as_member_expression()
            .map_or(callee, |member| unwrap(member.object()));
        if matches!(base, Expression::Identifier(id) if self.script_global(id).is_some() || self.has_eval_reference(id))
        {
            return Ok(None);
        }
        let target = if let Some((owner, name)) = member_path(call, self.m.scoping) {
            let Some(member) = global_member(owner, name) else {
                if owner == "console" {
                    return unsupported(call.span, &format!("console.{name}"));
                }
                return Ok(None);
            };
            RegisteredCall::Member(owner, name, member)
        } else if let Some((name, constructor)) = constructor_callee(&call.callee, self.m.scoping) {
            RegisteredCall::Constructor(name, constructor)
        } else {
            return Ok(None);
        };
        self.dispatch_registered(target, &call.callee, &call.arguments, call.span, false)
            .map(Some)
    }

    pub(super) fn construct_registered(
        &mut self,
        new: &NewExpression<'_>,
    ) -> Result<Option<String>> {
        if matches!(unwrap(&new.callee), Expression::Identifier(id) if self.script_global(id).is_some() || self.has_eval_reference(id))
        {
            return Ok(None);
        }
        let Some((name, constructor)) = constructor_callee(&new.callee, self.m.scoping) else {
            return Ok(None);
        };
        if constructor.input == ConstructorInput::Runtime || has_spread(&new.arguments) {
            return Ok(None);
        }
        self.dispatch_registered(
            RegisteredCall::Constructor(name, constructor),
            &new.callee,
            &new.arguments,
            new.span,
            true,
        )
        .map(Some)
    }

    fn dispatch_registered(
        &mut self,
        target: RegisteredCall<'_>,
        callee_expr: &Expression<'_>,
        arguments: &[Argument<'_>],
        span: Span,
        construct: bool,
    ) -> Result<String> {
        let (binding, member, id) = match target {
            RegisteredCall::Member(owner, name, member) => {
                let id = match member {
                    Member::Console(console) => console.id,
                    Member::Math { id, .. } | Member::Namespace(id) => id,
                };
                (owner, Some(name), id)
            }
            RegisteredCall::Constructor(name, constructor) => (name, None, constructor.id),
        };
        let fast_call = |g: &mut Self, args: &[String]| match target {
            RegisteredCall::Member(_, _, Member::Console(method)) => {
                Ok(g.call_console_intrinsic(method, args, arguments))
            }
            RegisteredCall::Member(_, _, Member::Math { limit, .. }) => {
                let consumed = limit.unwrap_or(args.len()).min(args.len());
                Ok(g.native_intrinsic_call(id, &args[..consumed]))
            }
            RegisteredCall::Member("Reflect", "apply", Member::Namespace(_)) => {
                g.call_reflect_apply(id, arguments, args, span)
            }
            RegisteredCall::Constructor(_, constructor)
                if constructor.input == ConstructorInput::CompiledMatcher =>
            {
                g.regexp_construct(id, arguments, args, span, construct)
            }
            RegisteredCall::Constructor(_, constructor)
                if constructor.input == ConstructorInput::CompiledSource =>
            {
                g.compile_function_constructor(id, arguments, args, span)
            }
            RegisteredCall::Constructor(name, _) => {
                let value = g.native_intrinsic_call(id, args);
                if name == "BigInt" {
                    g.flow.seed(g.value_flow(&value), Fact::BigInt);
                } else if name == "Object"
                    && let Some(arg) = args.first()
                {
                    g.propagate_boxed_bigint(arg, &value);
                }
                Ok(value)
            }
            RegisteredCall::Member(_, _, Member::Namespace(_)) => {
                Ok(g.native_intrinsic_call(id, args))
            }
        };

        if !self.observes_realm {
            if let RegisteredCall::Member("JSON", name, Member::Namespace(_)) = target
                && let Some(result) = self.specialize_json(name, arguments)?
            {
                return Ok(result);
            }
            let args = self.call_arguments(arguments)?;
            return fast_call(self, &args);
        }

        // Resolve and snapshot the reference before evaluating any argument.
        // The same guard result chooses dispatch after argument evaluation.
        let pristine = self.op(format!(
            "{dyn_op_intrinsic_pristine} {id}",
            dyn_op_intrinsic_pristine = crate::dyn_ops::DynOp::IntrinsicPristine
        ));
        let miss = self.block();
        let resolved = self.block();
        let unused = self.undefined();
        // The reference lookup cannot write bindings tracked as private.
        // Keep their reaching stores on both paths into argument evaluation.
        let reaching_stores = std::mem::take(&mut self.reaching_stores);
        self.term(format!(
            "cf.cond_br {pristine}, {resolved}({unused}, {unused}, {pristine} : !dyn.value, !dyn.value, i1), {miss}"
        ));
        self.start(&miss);
        let binding_value = self.realm_get(binding, false);
        let (callee, receiver) = if let Some(name) = member {
            let key = self.string(name.as_bytes());
            (
                self.object_get(&binding_value, &key, callee_expr.span()),
                binding_value,
            )
        } else {
            (binding_value, unused)
        };
        // A write invalidates the binding watchpoint permanently. If lookup
        // recovered the original intrinsic, this site can still use its compiled input.
        let recover_original = match target {
            RegisteredCall::Member("Reflect", "apply", Member::Namespace(_)) => true,
            RegisteredCall::Constructor(_, constructor) => {
                constructor.input != ConstructorInput::Runtime
            }
            _ => false,
        };
        let native_callee = if recover_original {
            let original = self.op(format!(
                "{dyn_op_intrinsic_value} {id}",
                dyn_op_intrinsic_value = crate::dyn_ops::DynOp::IntrinsicValue
            ));
            let same = self.binary(BinOp::StrictEquality, &callee, &original);
            self.truthy(&same)
        } else {
            pristine
        };
        self.term(format!(
            "cf.br {resolved}({callee}, {receiver}, {native_callee} : !dyn.value, !dyn.value, i1)"
        ));
        let snapshot = self.val();
        let this = self.val();
        let use_native = self.val();
        self.start(&format!(
            "{resolved}({snapshot}: !dyn.value, {this}: !dyn.value, {use_native}: i1)"
        ));
        self.reaching_stores = reaching_stores;
        self.flow
            .connect(self.value_flow(&callee), self.value_flow(&snapshot));

        let args = self.call_arguments(arguments)?;
        self.guarded_value(
            &use_native,
            |g| fast_call(g, &args),
            |g| {
                let receiver = (!construct).then_some(this.as_str());
                Ok(g.checked_value_call(callee_expr, &snapshot, receiver, &args, span))
            },
        )
    }

    pub(super) fn call_console_intrinsic(
        &mut self,
        intrinsic: Intrinsic,
        args: &[String],
        ast: &[Argument<'_>],
    ) -> String {
        let inspected = intrinsic.inspected(args.len());
        self.observe_console_arguments(&args[inspected.clone()], &ast[inspected]);
        let operands = &args[..intrinsic.consumed(args.len())];
        if intrinsic.needs_runtime_dispatch(self.observes_realm) {
            return self.native_intrinsic_call(intrinsic.id, operands);
        }
        self.line(format!(
            "{dyn_op_print}({}){}",
            operands.join(", "),
            intrinsic.attribute(),
            dyn_op_print = crate::dyn_ops::DynOp::Print
        ));
        if operands
            .iter()
            .all(|arg| self.string_bounds.contains_key(arg))
        {
            return self.undefined();
        }
        let status = self.op(dyn_op_name!(ConsoleStatus).into());
        self.check_console_exception(&status);
        status
    }

    pub(super) fn native_intrinsic_call(&mut self, id: usize, args: &[String]) -> String {
        self.checked_object_op(format!(
            "{dyn_op_intrinsic_call} {id} ({})",
            args.join(", "),
            dyn_op_intrinsic_call = crate::dyn_ops::DynOp::IntrinsicCall
        ))
    }

    pub(super) fn call_arguments(&mut self, arguments: &[Argument<'_>]) -> Result<Vec<String>> {
        arguments
            .iter()
            .map(|arg| match arg {
                Argument::SpreadElement(s) => unsupported(s.span, "spread arguments"),
                arg => self.expr(arg.to_expression()),
            })
            .collect()
    }
}
