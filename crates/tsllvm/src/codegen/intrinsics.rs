//! Registry-driven native calls with a generic property lookup on guard misses.
use oxc_ast_visit::{Visit, walk};
use oxc_syntax::scope::ScopeFlags;

use super::*;

use crate::intrinsic_registry::{
    Constructor, ConstructorInput, Intrinsic, Member, async_global, console_method, error_global,
    global_constructor, global_member, realm_namespace,
};

pub(super) fn realm_binding(name: &str) -> bool {
    realm_namespace(name) || global_constructor(name).is_some() || async_global(name)
}

fn member_path<'a, 'b>(
    call: &'b CallExpression<'a>,
    scoping: &Scoping,
) -> Option<(&'b str, &'b str)> {
    let Expression::StaticMemberExpression(member) = unwrap(&call.callee) else {
        return None;
    };
    let Expression::Identifier(object) = unwrap(&member.object) else {
        return None;
    };
    (object
        .reference_id
        .get()
        .and_then(|reference| scoping.get_reference(reference).symbol_id())
        .is_none()
        && !member.optional
        && !call.optional)
        .then_some((object.name.as_str(), member.property.name.as_str()))
}

fn constructor_callee<'a>(
    callee: &'a Expression<'_>,
    scoping: &Scoping,
) -> Option<(&'a str, Constructor)> {
    let Expression::Identifier(id) = unwrap(callee) else {
        return None;
    };
    if id
        .reference_id
        .get()
        .and_then(|reference| scoping.get_reference(reference).symbol_id())
        .is_some()
    {
        return None;
    }
    let name = id.name.as_str();
    global_constructor(name).map(|intrinsic| (name, intrinsic))
}

enum RegisteredCall<'a> {
    Member(&'a str, &'a str, Member),
    Constructor(&'a str, Constructor),
}

/// Unobserved console identities cannot be reached through a property store.
/// Looking up a realm binding as a value opens the realm to mutation via aliases.
pub(crate) fn observes_realm(
    program: &Program<'_>,
    scoping: &Scoping,
    is_console_require: impl Fn(Span) -> bool,
) -> bool {
    struct Observations<'s, F> {
        scoping: &'s Scoping,
        observes: bool,
        ordinary_depth: usize,
        script: bool,
        is_console_require: F,
    }
    impl<'a, F: Fn(Span) -> bool> Visit<'a> for Observations<'_, F> {
        fn visit_function(&mut self, function: &Function<'a>, flags: ScopeFlags) {
            self.ordinary_depth += 1;
            walk::walk_function(self, function, flags);
            self.ordinary_depth -= 1;
        }

        fn visit_call_expression(&mut self, call: &CallExpression<'a>) {
            if iterators::has_spread(&call.arguments) {
                self.observes = true;
            }
            let direct_console_require = matches!(unwrap(&call.callee), Expression::StaticMemberExpression(member)
                if !call.optional && !member.optional
                && console_method(member.property.name.as_str()).is_some()
                && matches!(unwrap(&member.object), Expression::CallExpression(require)
                    if (self.is_console_require)(require.span)));
            if direct_console_require
                || member_path(call, self.scoping).is_some_and(|(owner, name)| {
                    owner == "console" || global_member(owner, name).is_some()
                })
                || (!call.optional
                    && constructor_callee(&call.callee, self.scoping)
                        .is_some_and(|(_, ctor)| ctor.input != ConstructorInput::CompiledSource))
            {
                self.visit_arguments(&call.arguments);
            } else {
                self.observes |= (self.is_console_require)(call.span);
                walk::walk_call_expression(self, call);
            }
        }

        fn visit_new_expression(&mut self, new: &NewExpression<'a>) {
            if constructor_callee(&new.callee, self.scoping).is_some_and(|(_, constructor)| {
                constructor.input == ConstructorInput::CompiledMatcher
            }) {
                self.visit_arguments(&new.arguments);
            } else {
                walk::walk_new_expression(self, new);
            }
        }

        fn visit_if_statement(&mut self, statement: &IfStatement<'a>) {
            match static_conditions::boolean_literal(&statement.test) {
                Some(true) => self.visit_statement(&statement.consequent),
                Some(false) => {
                    if let Some(alternate) = &statement.alternate {
                        self.visit_statement(alternate);
                    }
                }
                None => walk::walk_if_statement(self, statement),
            }
        }

        fn visit_conditional_expression(&mut self, expression: &ConditionalExpression<'a>) {
            match static_conditions::boolean_literal(&expression.test) {
                Some(true) => self.visit_expression(&expression.consequent),
                Some(false) => self.visit_expression(&expression.alternate),
                None => walk::walk_conditional_expression(self, expression),
            }
        }

        fn visit_logical_expression(&mut self, expression: &LogicalExpression<'a>) {
            if let Some(selected) = static_conditions::literal_short_circuit(expression) {
                self.visit_expression(selected);
            } else {
                walk::walk_logical_expression(self, expression);
            }
        }

        fn visit_this_expression(&mut self, _: &ThisExpression) {
            self.observes |= self.script || self.ordinary_depth != 0;
        }

        fn visit_unary_expression(&mut self, expression: &UnaryExpression<'a>) {
            // A direct typeof probe does not expose the binding's value.
            if expression.operator == UnaryOperator::Typeof
                && matches!(unwrap(&expression.argument), Expression::Identifier(_))
            {
                return;
            }
            if expression.operator == UnaryOperator::Delete
                && matches!(unwrap(&expression.argument), Expression::Identifier(id)
                    if id.name == "Array" && id.reference_id.get()
                        .and_then(|id| self.scoping.get_reference(id).symbol_id())
                        .is_none())
            {
                self.observes = true;
            }
            walk::walk_unary_expression(self, expression);
        }

        fn visit_identifier_reference(&mut self, id: &IdentifierReference<'a>) {
            let name = id.name.as_str();
            if let Some(reference) = id
                .reference_id
                .get()
                .map(|id| self.scoping.get_reference(id))
                && reference.symbol_id().is_none()
            {
                self.observes |= if name == "Array" {
                    reference.is_write()
                } else {
                    realm_binding(name)
                        || (reference.is_write()
                            && (name != "arguments" || self.ordinary_depth == 0)
                            && !is_host_global(name))
                };
            }
        }
    }

    let mut observations = Observations {
        scoping,
        observes: false,
        ordinary_depth: 0,
        script: program.source_type.is_script(),
        is_console_require,
    };
    observations.visit_program(program);
    observations.observes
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
            "dyn.realm.get {}, {}",
            mlir_str(name.as_bytes()),
            u8::from(allow_missing)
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
        let value = self.op("dyn.realm.global".into());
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
        if constructor.input == ConstructorInput::Runtime || iterators::has_spread(&new.arguments) {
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
        let pristine = self.op(format!("dyn.intrinsic.pristine {id}"));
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
            let original = self.op(format!("dyn.intrinsic.value {id}"));
            let same = self.binary("seq", &callee, &original);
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
            "dyn.print({}){}",
            operands.join(", "),
            intrinsic.attribute()
        ));
        if operands
            .iter()
            .all(|arg| self.string_bounds.contains_key(arg))
        {
            return self.undefined();
        }
        let status = self.op("dyn.console.status".into());
        self.check_console_exception(&status);
        status
    }

    pub(super) fn native_intrinsic_call(&mut self, id: usize, args: &[String]) -> String {
        self.checked_object_op(format!("dyn.intrinsic.call {id} ({})", args.join(", ")))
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
