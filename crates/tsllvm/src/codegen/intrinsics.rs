//! Registry-driven native calls with a generic property lookup on guard misses.
use oxc_ast_visit::{Visit, walk};
use oxc_syntax::scope::ScopeFlags;

use super::math::{MathMethod, math_method, numeric_global};
use super::*;

use crate::modules::builtins::{
    Constructor, Intrinsic, console_method, global_constructor, global_method, global_namespace,
};

pub(super) fn realm_binding(name: &str) -> bool {
    matches!(
        name,
        "globalThis" | "global" | "console" | "parseInt" | "parseFloat" | "Array"
    ) || numeric_global(name)
        || global_constructor(name).is_some()
        || global_namespace(name)
        || async_functions::async_global(name)
}

fn global_member<'a, 'b>(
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
    Console(&'a str, Intrinsic),
    Math(MathMethod<'static>),
    Constructor(&'a str, Constructor),
    Namespace(&'a str, &'a str, usize),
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
                || math_method(call, self.scoping).is_some()
                || global_member(call, self.scoping).is_some_and(|(owner, name)| {
                    owner == "console" || global_method(owner, name).is_some()
                })
                || (!call.optional && constructor_callee(&call.callee, self.scoping).is_some())
            {
                self.visit_arguments(&call.arguments);
            } else {
                self.observes |= (self.is_console_require)(call.span);
                walk::walk_call_expression(self, call);
            }
        }

        fn visit_new_expression(&mut self, new: &NewExpression<'a>) {
            if constructor_callee(&new.callee, self.scoping)
                .is_some_and(|(_, constructor)| constructor.needs_compiled_matcher)
            {
                self.visit_arguments(&new.arguments);
            } else {
                walk::walk_new_expression(self, new);
            }
        }

        fn visit_this_expression(&mut self, _: &ThisExpression) {
            self.observes |= self.script || self.ordinary_depth != 0;
        }

        fn visit_unary_expression(&mut self, expression: &UnaryExpression<'a>) {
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
        if name == "localeCompare" {
            return unsupported(
                member.span,
                "String.prototype.localeCompare (requires Intl)",
            );
        }
        if let Expression::Identifier(owner) = unwrap(&member.object)
            && self.symbol(owner).is_none()
        {
            match (owner.name.as_str(), name) {
                ("console", _) if console_method(name).is_none() => {
                    return unsupported(member.span, &format!("console.{name}"));
                }
                ("process", "argv" | "argv0" | "env" | "stdin" | "stdout" | "stderr") => {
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
            "globalThis" | "global" => Fact::RealmGlobal,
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
        let target = if let Some(method) = math_method(call, self.m.scoping) {
            RegisteredCall::Math(method)
        } else if let Some((owner, name)) = global_member(call, self.m.scoping) {
            if owner == "console" {
                let Some(intrinsic) = console_method(name) else {
                    return unsupported(call.span, &format!("console.{name}"));
                };
                RegisteredCall::Console(name, intrinsic)
            } else if let Some(id) = global_method(owner, name) {
                RegisteredCall::Namespace(owner, name, id)
            } else {
                return Ok(None);
            }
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
        let Some((name, constructor)) = constructor_callee(&new.callee, self.m.scoping) else {
            return Ok(None);
        };
        if !constructor.needs_compiled_matcher {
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
            RegisteredCall::Console(name, console) => ("console", Some(name), console.id),
            RegisteredCall::Math(method) => ("Math", Some(method.name), method.id),
            RegisteredCall::Constructor(name, constructor) => (name, None, constructor.id),
            RegisteredCall::Namespace(owner, name, id) => (owner, Some(name), id),
        };
        let fast_call = |g: &mut Self, args: &[String]| match target {
            RegisteredCall::Console(_, method) => {
                Ok(g.call_console_intrinsic(method, args, arguments))
            }
            RegisteredCall::Math(method) => {
                Ok(g.native_intrinsic_call(id, &args[..method.consumed(args.len())]))
            }
            RegisteredCall::Constructor(_, constructor) if constructor.needs_compiled_matcher => {
                g.regexp_construct(id, arguments, args, span, construct)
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
            RegisteredCall::Namespace(_, _, _) => Ok(g.native_intrinsic_call(id, args)),
        };

        if !self.observes_realm {
            if let RegisteredCall::Namespace("JSON", name, _) = target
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
        // recovered the original constructor, this site still owns its matcher.
        let native_callee = match target {
            RegisteredCall::Constructor(_, constructor) if constructor.needs_compiled_matcher => {
                let original = self.op(format!("dyn.intrinsic.value {id}"));
                let same = self.binary("seq", &callee, &original);
                self.truthy(&same)
            }
            _ => pristine,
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
        self.flow
            .connect(self.value_flow(&callee), self.value_flow(&snapshot));

        let args = self.call_arguments(arguments)?;
        let fast = self.block();
        let generic = self.block();
        let done = self.block();
        self.term(format!("cf.cond_br {use_native}, {fast}, {generic}"));
        self.start(&fast);
        let native = fast_call(self, &args)?;
        self.term(format!("cf.br {done}({native} : !dyn.value)"));

        self.start(&generic);
        let label = self.callee_label(callee_expr);
        let operands = args.join(", ");
        let result = if construct {
            let result = self.op(format!("dyn.construct {snapshot}({operands}) {label}"));
            self.flow.new_object(self.value_flow(&result));
            self.flow
                .seed_builtin_exception(self.body_id, self.handlers.last().cloned());
            result
        } else {
            self.op(format!("dyn.invoke {snapshot}, {this}({operands}) {label}"))
        };
        self.check_call(&result, None, &snapshot, &args, span);
        self.term(format!("cf.br {done}({result} : !dyn.value)"));

        let value = self.start_with_arg(&done);
        for source in [native, result] {
            self.flow
                .connect(self.value_flow(&source), self.value_flow(&value));
        }
        Ok(value)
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

    pub(super) fn intrinsic_value(&mut self, intrinsic: Intrinsic) -> String {
        let value = self.op(format!("dyn.intrinsic.value {}", intrinsic.id));
        self.flow
            .seed(self.value_flow(&value), Fact::Intrinsic(intrinsic));
        value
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
