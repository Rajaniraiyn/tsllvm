//! Static dynamic-source candidates and guards for forwarded argument lists.

use super::*;
use crate::intrinsic_registry::internal_intrinsic;
use dynamic_function::FunctionKind;
use source_arguments::StaticArgument;

#[derive(Clone)]
pub(in crate::codegen) enum Candidate {
    String(Vec<u16>),
    Eval,
    Constructor(FunctionKind),
}

impl<'a> Module<'a, '_> {
    pub(in crate::codegen) fn plan_dynamic_parameters(&mut self, calls: &[&CallExpression<'a>]) {
        let mut inputs = Vec::new();
        for call in calls {
            let Expression::Identifier(callee) = unwrap(&call.callee) else {
                continue;
            };
            let Some(params) = self.local_call_parameters(callee) else {
                continue;
            };
            let mut seen = std::collections::HashSet::new();
            for (index, parameter) in params.items.iter().enumerate().rev() {
                if let BindingPattern::BindingIdentifier(id) = &parameter.pattern
                    && let Some(symbol) = id.symbol_id.get()
                    && seen.insert(symbol)
                    && let Some(argument) = call.arguments.get(index)
                {
                    inputs.push((symbol, argument.to_expression()));
                }
            }
        }

        // These are candidates, including when the function escapes or either
        // binding is reassigned. The call inside the helper still checks the
        // captured intrinsic identity and the actual source arguments.
        loop {
            let mut changed = false;
            for &(symbol, argument) in &inputs {
                if self.dynamic_sources.contains_key(&symbol) {
                    continue;
                }
                let candidate = if self.eval_reference(argument, 0) {
                    Some(Candidate::Eval)
                } else {
                    self.dynamic_constructor_kind(argument, 0)
                        .map(Candidate::Constructor)
                };
                if let Some(candidate) = candidate {
                    self.dynamic_sources.insert(symbol, candidate);
                    changed = true;
                }
            }
            if !changed {
                break;
            }
        }
    }

    fn local_call_parameters(
        &self,
        callee: &IdentifierReference<'_>,
    ) -> Option<&'a FormalParameters<'a>> {
        let symbol = self.symbol(callee)?;
        if let Some(&function) = self.closures.declarations.get(&symbol) {
            return self.fns[function].node.params();
        }
        match unwrap(self.initializers.get(&symbol)?.expression()?) {
            Expression::FunctionExpression(function) => Some(&function.params),
            Expression::ArrowFunctionExpression(function) => Some(&function.params),
            _ => None,
        }
    }
}

impl Module<'_, '_> {
    pub(in crate::codegen) fn object_property_initializer<'a>(
        &'a self,
        base: &'a Expression<'a>,
        key: &str,
        depth: usize,
    ) -> Option<&'a Expression<'a>> {
        if depth >= 64 {
            return None;
        }
        match unwrap(base) {
            Expression::Identifier(id) => {
                let initializer = self.initializers.get(&self.symbol(id)?)?.expression()?;
                self.object_property_initializer(initializer, key, depth + 1)
            }
            Expression::ObjectExpression(object) => {
                for property in object.properties.iter().rev() {
                    let ObjectPropertyKind::ObjectProperty(property) = property else {
                        // A later spread can replace the property.
                        return None;
                    };
                    if property_name(&property.key)? != key {
                        continue;
                    }
                    let sets_prototype = !property.shorthand
                        && !property.method
                        && property.key.is_specific_literal_name("__proto__");
                    return (property.kind == PropertyKind::Init && !sets_prototype)
                        .then_some(&property.value);
                }
                None
            }
            _ => None,
        }
    }

    pub(in crate::codegen) fn dynamic_binding_candidate(
        &self,
        symbol: SymbolId,
    ) -> Option<Candidate> {
        self.dynamic_sources.get(&symbol).cloned().or_else(|| {
            self.binding_source_candidate(symbol)
                .map(Candidate::String)
                .or_else(|| {
                    self.eval_binding_candidate(symbol, 0)
                        .then_some(Candidate::Eval)
                })
                .or_else(|| {
                    self.constructor_binding_candidate(symbol, 0)
                        .map(Candidate::Constructor)
                })
        })
    }
}

#[derive(Clone, Copy)]
pub(in crate::codegen) enum Initializer<'a> {
    Expression(&'a Expression<'a>),
    IteratorElement(&'a Expression<'a>),
    Property(&'a Expression<'a>, &'a str),
}

impl<'a> Initializer<'a> {
    pub(in crate::codegen) fn expression(&self) -> Option<&'a Expression<'a>> {
        match self {
            Self::Expression(value) => Some(value),
            Self::IteratorElement(_) | Self::Property(..) => None,
        }
    }

    pub(super) fn candidate_expression(&self) -> Option<&'a Expression<'a>> {
        match self {
            Self::Expression(value) | Self::IteratorElement(value) => Some(value),
            Self::Property(..) => None,
        }
    }
}

pub(in crate::codegen) fn record_initializers<'a>(
    pattern: &'a BindingPattern<'a>,
    value: &'a Expression<'a>,
    initializers: &mut HashMap<SymbolId, Initializer<'a>>,
) {
    match pattern {
        BindingPattern::BindingIdentifier(id) => {
            initializers.insert(id.symbol_id.get().unwrap(), Initializer::Expression(value));
        }
        BindingPattern::ObjectPattern(object) => {
            for property in &object.properties {
                if let BindingPattern::BindingIdentifier(id) = &property.value
                    && let Some(key) = property_name(&property.key)
                {
                    initializers.insert(
                        id.symbol_id.get().unwrap(),
                        Initializer::Property(value, key),
                    );
                }
            }
        }
        BindingPattern::ArrayPattern(pattern)
            if let Expression::ArrayExpression(array) = unwrap(value) =>
        {
            for (binding, item) in pattern.elements.iter().zip(&array.elements) {
                if matches!(item, ArrayExpressionElement::SpreadElement(_)) {
                    break;
                }
                if let Some(BindingPattern::BindingIdentifier(id)) = binding
                    && let Some(item) = item.as_expression()
                {
                    initializers.insert(
                        id.symbol_id.get().unwrap(),
                        Initializer::IteratorElement(item),
                    );
                }
            }
        }
        _ => {}
    }
}

#[derive(Clone, Copy)]
pub(super) enum Forwarder {
    Call,
    Apply,
}

pub(super) fn forwarder<'a>(callee: &'a Expression<'_>) -> Option<(&'a Expression<'a>, Forwarder)> {
    let (target, name) = dynamic_function::member_key(callee)?;
    match name {
        "call" => Some((target, Forwarder::Call)),
        "apply" => Some((target, Forwarder::Apply)),
        _ => None,
    }
}

#[derive(Clone, Copy)]
enum Target {
    Eval,
    Constructor(FunctionKind),
}

struct CompiledSource {
    target: Target,
    parameters: String,
    body: String,
}

impl Target {
    fn limit(self) -> Option<usize> {
        matches!(self, Self::Eval).then_some(1)
    }

    fn identity(self, g: &mut FnGen<'_, '_, '_>, callee: &str) -> String {
        let value = match self {
            Self::Eval => g.matches_eval(callee),
            Self::Constructor(kind) => kind.matches_callee(g, callee),
        };
        g.truthy(&value)
    }

    fn prepare(
        self,
        g: &FnGen<'_, '_, '_>,
        values: &[StaticArgument],
        span: Span,
    ) -> Result<Option<CompiledSource>> {
        let parts = match self {
            Self::Eval => match values.first() {
                Some(StaticArgument::String(units)) => {
                    let Ok(source) = String::from_utf16(units) else {
                        return unsupported(span, "eval source containing lone surrogates");
                    };
                    Some((String::new(), source))
                }
                _ => None,
            },
            Self::Constructor(_) => g.constructor_parts(values, span)?,
        };
        Ok(parts.map(|(parameters, body)| CompiledSource {
            target: self,
            parameters,
            body,
        }))
    }
}

impl CompiledSource {
    fn compile(&self, g: &mut FnGen<'_, '_, '_>, span: Span, direct: bool) -> Result<String> {
        match self.target {
            Target::Eval => {
                let site = direct
                    .then(|| g.m.direct_eval_sites.get(&span.start))
                    .flatten();
                g.compile_eval_script(&self.body, span, site)
            }
            Target::Constructor(kind) => {
                g.compile_dynamic_function(kind, &self.parameters, &self.body, span)
            }
        }
    }
}

impl Module<'_, '_> {
    fn dynamic_target(&self, expression: &Expression<'_>, construct: bool) -> Option<Target> {
        if !construct && self.eval_reference(expression, 0) {
            Some(Target::Eval)
        } else {
            self.dynamic_constructor_kind(expression, 0)
                .map(Target::Constructor)
        }
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn matches_static_values(
        &mut self,
        values: &[StaticArgument],
        arguments: &[String],
    ) -> Option<String> {
        let mut condition = None;
        for (value, actual) in values.iter().zip(arguments) {
            if let StaticArgument::String(units) = value {
                let text = String::from_utf16(units).expect("validated dynamic source");
                if self
                    .constant_strings
                    .get(actual)
                    .is_some_and(|value| *value == text.as_bytes())
                {
                    continue;
                }
            }
            let expected = value.constant(self);
            let same = self.binary(BinOp::StrictEquality, actual, &expected);
            let same = self.truthy(&same);
            condition = Some(condition.map_or(same.clone(), |previous| {
                self.op(format!("arith.andi {previous}, {same} : i1"))
            }));
        }
        condition
    }

    pub(in crate::codegen) fn guard_static_values(
        &mut self,
        callee: String,
        values: &[StaticArgument],
        arguments: &[String],
    ) -> String {
        if let Some(arguments) = self.matches_static_values(values, arguments) {
            self.op(format!("arith.andi {callee}, {arguments} : i1"))
        } else {
            callee
        }
    }

    fn matches_static_arguments(
        &mut self,
        values: &[StaticArgument],
        list: &str,
        exact: bool,
    ) -> String {
        let exact = self.bounded(
            format!(
                "{dyn_op_bool} {exact}",
                dyn_op_bool = crate::dyn_ops::DynOp::Bool
            ),
            5,
        );
        let mut expected = vec![list.to_owned(), exact];
        for value in values {
            expected.push(value.constant(self));
        }
        let same =
            self.native_intrinsic_call(internal_intrinsic("matches_dynamic_arguments"), &expected);
        self.truthy(&same)
    }

    pub(in crate::codegen) fn call_reflect_apply(
        &mut self,
        intrinsic: usize,
        ast: &[Argument<'_>],
        args: &[String],
        span: Span,
    ) -> Result<String> {
        let [callee, _, list, ..] = ast else {
            return Ok(self.native_intrinsic_call(intrinsic, args));
        };
        let callee = callee.to_expression();
        let Some(target) = self.m.dynamic_target(callee, false) else {
            return Ok(self.native_intrinsic_call(intrinsic, args));
        };
        let mut values = Vec::new();
        if self
            .m
            .static_array_values(list.to_expression(), &mut values, target.limit(), 0)
            .is_none()
        {
            return Ok(self.native_intrinsic_call(intrinsic, args));
        }
        let Some(source) = target.prepare(self, &values, span)? else {
            return Ok(self.native_intrinsic_call(intrinsic, args));
        };
        let same = target.identity(self, &args[0]);
        let snapshot = ApplySnapshot {
            callee,
            target: &args[0],
            receiver: &args[1],
            list: &args[2],
            allow_nullish: false,
        };
        self.guarded_value(
            &same,
            |g| g.call_apply_snapshot(snapshot, &source, &values, span),
            |g| Ok(g.native_intrinsic_call(intrinsic, args)),
        )
    }

    fn call_apply_snapshot(
        &mut self,
        apply: ApplySnapshot<'_, '_>,
        source: &CompiledSource,
        values: &[StaticArgument],
        span: Span,
    ) -> Result<String> {
        let allow_nullish = self.bounded(
            format!(
                "{dyn_op_bool} {}",
                apply.allow_nullish,
                dyn_op_bool = crate::dyn_ops::DynOp::Bool
            ),
            5,
        );
        let list = self.native_intrinsic_call(
            internal_intrinsic("snapshot_apply_arguments"),
            &[apply.list.to_owned(), allow_nullish],
        );
        let same = self.matches_static_arguments(values, &list, source.target.limit().is_none());
        self.guarded_value(
            &same,
            |g| source.compile(g, span, false),
            |g| {
                Ok(g.invoke_spread(
                    apply.callee,
                    apply.target,
                    Some(apply.receiver),
                    &list,
                    span,
                ))
            },
        )
    }

    pub(in crate::codegen) fn call_dynamic_spread(
        &mut self,
        callee: &Expression<'_>,
        value: &str,
        receiver: Option<&str>,
        ast: &[Argument<'_>],
        list: &str,
        span: Span,
    ) -> Result<Option<String>> {
        let Some(target) = self.m.dynamic_target(callee, receiver.is_none()) else {
            return Ok(None);
        };
        let Some(values) = self.m.static_argument_values(ast, target.limit()) else {
            return Ok(None);
        };
        let Some(source) = target.prepare(self, &values, span)? else {
            return Ok(None);
        };
        let same_callee = target.identity(self, value);
        let same_args = self.matches_static_arguments(&values, list, target.limit().is_none());
        let same = self.op(format!("arith.andi {same_callee}, {same_args} : i1"));
        self.guarded_value(
            &same,
            |g| source.compile(g, span, true),
            |g| Ok(g.invoke_spread(callee, value, receiver, list, span)),
        )
        .map(Some)
    }

    pub(in crate::codegen) fn call_dynamic_forwarder(
        &mut self,
        call: &CallExpression<'_>,
        method: &str,
        receiver: &str,
        arguments: &[String],
    ) -> Result<Option<String>> {
        let Some((callee, forwarder)) = forwarder(&call.callee) else {
            return Ok(None);
        };
        let Some(target) = self.m.dynamic_target(callee, false) else {
            return Ok(None);
        };
        let Some(this_arg) = arguments.first() else {
            return Ok(None);
        };
        let is_apply = matches!(forwarder, Forwarder::Apply);
        let values = match forwarder {
            Forwarder::Call => self
                .m
                .static_argument_values(&call.arguments[1..], target.limit()),
            Forwarder::Apply => {
                let Some(list) = call.arguments.get(1).and_then(Argument::as_expression) else {
                    return Ok(None);
                };
                let mut values = Vec::new();
                self.m
                    .static_array_values(list, &mut values, target.limit(), 0)
                    .map(|()| values)
            }
        };
        let Some(values) = values else {
            return Ok(None);
        };
        let Some(source) = target.prepare(self, &values, call.span)? else {
            return Ok(None);
        };
        let apply = self.bounded(
            format!(
                "{dyn_op_bool} {is_apply}",
                dyn_op_bool = crate::dyn_ops::DynOp::Bool
            ),
            5,
        );
        let same_method = self.native_intrinsic_call(
            internal_intrinsic("matches_dynamic_forwarder"),
            &[method.to_owned(), apply],
        );
        let same_method = self.truthy(&same_method);
        let same_target = target.identity(self, receiver);
        let mut same = self.op(format!("arith.andi {same_method}, {same_target} : i1"));
        if !is_apply {
            same = self.guard_static_values(same, &values, &arguments[1..]);
        }
        self.guarded_value(
            &same,
            |g| {
                if !is_apply {
                    return source.compile(g, call.span, false);
                }
                let snapshot = ApplySnapshot {
                    callee,
                    target: receiver,
                    receiver: this_arg,
                    list: &arguments[1],
                    allow_nullish: true,
                };
                g.call_apply_snapshot(snapshot, &source, &values, call.span)
            },
            |g| {
                Ok(
                    g.checked_value_call(
                        &call.callee,
                        method,
                        Some(receiver),
                        arguments,
                        call.span,
                    ),
                )
            },
        )
        .map(Some)
    }
}

struct ApplySnapshot<'a, 'ast> {
    callee: &'a Expression<'ast>,
    target: &'a str,
    receiver: &'a str,
    list: &'a str,
    allow_nullish: bool,
}
