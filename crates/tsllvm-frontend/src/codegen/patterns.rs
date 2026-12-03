use super::*;

pub(super) fn simple_parameters(params: &FormalParameters<'_>) -> bool {
    params.rest.is_none()
        && params.items.iter().all(|p| {
            p.initializer.is_none() && matches!(p.pattern, BindingPattern::BindingIdentifier(_))
        })
}

pub(super) fn observed_rest<'p, 'a>(
    params: &'p FormalParameters<'a>,
    scoping: &Scoping,
) -> Option<&'p BindingPattern<'a>> {
    let pattern = &params.rest.as_ref()?.rest.argument;
    if let BindingPattern::BindingIdentifier(id) = pattern
        && scoping.symbol_is_unused(id.symbol_id.get().expect("semantic ran"))
    {
        return None;
    }
    Some(pattern)
}

pub(super) fn has_parameter_expressions(params: &FormalParameters<'_>) -> bool {
    params
        .items
        .iter()
        .any(|param| param.initializer.is_some() || has_binding_expressions(&param.pattern))
        || params
            .rest
            .as_ref()
            .is_some_and(|rest| has_binding_expressions(&rest.rest.argument))
}

fn has_binding_expressions(pattern: &BindingPattern<'_>) -> bool {
    match pattern {
        BindingPattern::AssignmentPattern(_) => true,
        BindingPattern::ObjectPattern(pattern) => pattern.properties.iter().any(|property| {
            property.key.as_expression().is_some() || has_binding_expressions(&property.value)
        }),
        BindingPattern::ArrayPattern(pattern) => {
            pattern
                .elements
                .iter()
                .flatten()
                .any(has_binding_expressions)
                || pattern
                    .rest
                    .as_ref()
                    .is_some_and(|rest| has_binding_expressions(&rest.argument))
        }
        BindingPattern::BindingIdentifier(_) => false,
    }
}

enum PatternTarget<'p, 'a> {
    Binding(&'p BindingPattern<'a>),
    Assignment(&'p AssignmentTarget<'a>, Option<&'p Expression<'a>>),
    Identifier(&'p IdentifierReference<'a>, Option<&'p Expression<'a>>),
}

impl<'p, 'a> PatternTarget<'p, 'a> {
    fn assignment(target: &'p AssignmentTarget<'a>, init: Option<&'p Expression<'a>>) -> Self {
        match target {
            AssignmentTarget::AssignmentTargetIdentifier(id) => Self::Identifier(id, init),
            _ => Self::Assignment(target, init),
        }
    }
}

impl<'p, 'a> From<&'p AssignmentTargetMaybeDefault<'a>> for PatternTarget<'p, 'a> {
    fn from(target: &'p AssignmentTargetMaybeDefault<'a>) -> Self {
        match target {
            AssignmentTargetMaybeDefault::AssignmentTargetWithDefault(target) => {
                Self::assignment(&target.binding, Some(&target.init))
            }
            target => Self::assignment(target.to_assignment_target(), None),
        }
    }
}

enum PatternKey<'p, 'a> {
    Property(&'p PropertyKey<'a>),
    Shorthand(&'p IdentifierReference<'a>),
}

impl FnGen<'_, '_, '_> {
    pub(super) fn reset_pattern(&mut self, pattern: &BindingPattern<'_>) {
        for id in pattern.get_binding_identifiers() {
            self.reset_lexical(id);
        }
    }

    pub(super) fn initialize_parameters(&mut self, params: &FormalParameters<'_>) -> Result<()> {
        for param in &params.items {
            self.reset_pattern(&param.pattern);
        }
        let rest = observed_rest(params, self.m.scoping);
        if let Some(rest) = rest {
            self.reset_pattern(rest);
        }
        for (i, param) in params.items.iter().enumerate() {
            let arg = format!("%arg{i}");
            self.flow.connect(
                Flow::Argument(self.function_id(self.idx), i),
                self.value_flow(&arg),
            );
            let value = self.default_value(
                &arg,
                param.initializer.as_deref(),
                param
                    .pattern
                    .get_identifier_name()
                    .map(|name| name.as_str())
                    .unwrap_or(""),
            )?;
            self.bind_pattern(
                &param.pattern,
                &value,
                PatternOrigin::Parameter {
                    has_default: param.initializer.is_some(),
                },
            )?;
        }
        if let Some(rest) = rest {
            let start = params.items.len();
            let array = self.checked_object_op(format!(
                "{dyn_op_rest} %args, %argc, {start}",
                dyn_op_rest = crate::dyn_ops::DynOp::Rest
            ));
            self.flow.new_object(self.value_flow(&array));
            self.flow.seed(self.value_flow(&array), Fact::Array);
            self.flow.write_array_element(
                self.value_flow(&array),
                Flow::AllArguments(self.function_id(self.idx)),
            );
            self.bind_pattern(rest, &array, PatternOrigin::Nested)?;
        }
        Ok(())
    }

    pub(super) fn default_value(
        &mut self,
        input: &str,
        init: Option<&Expression<'_>>,
        name: &str,
    ) -> Result<String> {
        let Some(init) = init else {
            return Ok(input.into());
        };
        let undefined = self.undefined();
        let equal = self.binary(BinOp::StrictEquality, input, &undefined);
        let missing = self.truthy(&equal);
        let evaluate = self.block();
        let present = self.block();
        let join = self.block();
        self.term(format!("cf.cond_br {missing}, {evaluate}, {present}"));
        self.start(&present);
        self.term(format!("cf.br {join}({input} : !dyn.value)"));
        self.start(&evaluate);
        let default = self.named_expr(init, name)?;
        self.term(format!("cf.br {join}({default} : !dyn.value)"));
        let result = self.start_with_arg(&join);
        self.flow
            .connect(self.value_flow(input), self.value_flow(&result));
        self.flow
            .connect(self.value_flow(&default), self.value_flow(&result));
        Ok(result)
    }

    pub(super) fn static_or_computed_key(&mut self, key: &PropertyKey<'_>) -> Result<String> {
        if let Some(name) = key.literal_name() {
            return Ok(self.string(name.as_js_str().as_bytes()));
        }
        let Some(expr) = key.as_expression() else {
            return unsupported(key.span(), "this property key");
        };
        let value = self.expr(expr)?;
        Ok(self.checked_object_op(format!(
            "{dyn_op_property_key} {value}",
            dyn_op_property_key = crate::dyn_ops::DynOp::PropertyKey
        )))
    }

    pub(super) fn bind_pattern(
        &mut self,
        pattern: &BindingPattern<'_>,
        value: &str,
        origin: PatternOrigin<'_, '_>,
    ) -> Result<()> {
        match pattern {
            BindingPattern::BindingIdentifier(id) => {
                self.store_binding(id.symbol_id.get().unwrap(), value);
            }
            BindingPattern::AssignmentPattern(p) => {
                let name = p
                    .left
                    .get_identifier_name()
                    .map(|name| name.as_str())
                    .unwrap_or("");
                let value = self.default_value(value, Some(&p.right), name)?;
                self.bind_pattern(&p.left, &value, origin)?;
            }
            BindingPattern::ObjectPattern(p) => {
                let first = p.properties.first();
                let key = first.and_then(|p| p.key.literal_name());
                let property_load = matches!(origin, PatternOrigin::Nested) && key.is_some()
                    || first.is_some_and(|p| {
                        matches!(p.value, BindingPattern::AssignmentPattern(_))
                            && !p.key.is_computed()
                    });
                self.require_object_coercible(
                    value,
                    origin,
                    key.as_ref().and_then(|name| name.as_str()),
                    property_load,
                );
                let properties = p.properties.iter().map(|prop| {
                    (
                        PatternKey::Property(&prop.key),
                        PatternTarget::Binding(&prop.value),
                        prop.span,
                    )
                });
                let rest = p
                    .rest
                    .as_ref()
                    .map(|rest| PatternTarget::Binding(&rest.argument));
                self.object_pattern(value, properties, rest)?;
            }
            BindingPattern::ArrayPattern(p) => {
                let elements = p
                    .elements
                    .iter()
                    .map(|element| element.as_ref().map(PatternTarget::Binding));
                let rest = p
                    .rest
                    .as_ref()
                    .map(|rest| PatternTarget::Binding(&rest.argument));
                self.array_pattern(value, origin, elements, rest)?;
            }
        }
        Ok(())
    }

    pub(super) fn copy_data_properties(
        &mut self,
        target: Option<&str>,
        source: &str,
        excluded: &[String],
    ) -> String {
        let fresh;
        let target = match target {
            Some(target) => target,
            None => {
                fresh = self.op(dyn_op_name!(ObjectNew).into());
                self.flow.new_object(self.value_flow(&fresh));
                &fresh
            }
        };
        let result = self.checked_object_op(format!(
            "{dyn_op_copy_data_properties} {target}, {source}({})",
            excluded.join(", "),
            dyn_op_copy_data_properties = crate::dyn_ops::DynOp::CopyDataProperties
        ));
        self.flow
            .connect(self.value_flow(target), self.value_flow(&result));
        self.flow
            .copy_properties(self.value_flow(source), self.value_flow(target));
        result
    }

    pub(super) fn assign_target(
        &mut self,
        target: &AssignmentTarget<'_>,
        value: &str,
        origin: PatternOrigin<'_, '_>,
    ) -> Result<()> {
        match target {
            AssignmentTarget::ObjectAssignmentTarget(pattern) => {
                self.assign_object(pattern, value, origin)
            }
            AssignmentTarget::ArrayAssignmentTarget(pattern) => {
                self.assign_array(pattern, value, origin)
            }
            _ => {
                self.write_pattern_target(PatternTarget::assignment(target, None), |_| value.into())
            }
        }
    }

    // Assignment evaluates the reference before getting the source
    // value, running a default, or collecting rest.
    fn write_pattern_target(
        &mut self,
        target: PatternTarget<'_, '_>,
        get: impl FnOnce(&mut Self) -> String,
    ) -> Result<()> {
        let (target, init) = match target {
            PatternTarget::Binding(pattern) => {
                let value = get(self);
                return self.bind_pattern(pattern, &value, PatternOrigin::Nested);
            }
            PatternTarget::Identifier(id, init) => {
                self.write_ident_with(id, |g| {
                    let value = get(g);
                    g.default_value(&value, init, id.name.as_str())
                })?;
                return Ok(());
            }
            PatternTarget::Assignment(target, init) => (target, init),
        };
        let reference = target
            .as_member_expression()
            .map(|member| self.member_reference(member))
            .transpose()?;
        let value = get(self);
        let value = self.default_value(&value, init, "")?;
        if let Some(reference) = reference {
            self.set_reference(&reference, &value);
            return Ok(());
        }
        match target {
            AssignmentTarget::ObjectAssignmentTarget(pattern) => {
                self.assign_object(pattern, &value, PatternOrigin::Nested)
            }
            AssignmentTarget::ArrayAssignmentTarget(pattern) => {
                self.assign_array(pattern, &value, PatternOrigin::Nested)
            }
            _ => unsupported(target.span(), "this destructuring assignment target"),
        }
    }

    fn array_pattern<'p, 'a: 'p>(
        &mut self,
        value: &str,
        origin: PatternOrigin<'_, '_>,
        elements: impl Iterator<Item = Option<PatternTarget<'p, 'a>>>,
        rest: Option<PatternTarget<'p, 'a>>,
    ) -> Result<()> {
        self.with_pattern_iterator(value, origin, |compiler, record| {
            for element in elements {
                if let Some(target) = element {
                    compiler.write_pattern_target(target, |g| g.iterator_step(record, true))?;
                } else {
                    compiler.iterator_step(record, false);
                }
            }
            if let Some(target) = rest {
                compiler.write_pattern_target(target, |g| g.iterator_collect(record))?;
            }
            Ok(())
        })
    }

    fn assign_array(
        &mut self,
        pattern: &ArrayAssignmentTarget<'_>,
        value: &str,
        origin: PatternOrigin<'_, '_>,
    ) -> Result<()> {
        let elements = pattern
            .elements
            .iter()
            .map(|element| element.as_ref().map(PatternTarget::from));
        let rest = pattern
            .rest
            .as_ref()
            .map(|rest| PatternTarget::assignment(&rest.target, None));
        self.array_pattern(value, origin, elements, rest)
    }

    fn object_pattern<'p, 'a: 'p>(
        &mut self,
        value: &str,
        properties: impl Iterator<Item = (PatternKey<'p, 'a>, PatternTarget<'p, 'a>, Span)>,
        rest: Option<PatternTarget<'p, 'a>>,
    ) -> Result<()> {
        let mut excluded = Vec::new();
        for (key, target, span) in properties {
            let key = match key {
                PatternKey::Property(key) => self.static_or_computed_key(key)?,
                PatternKey::Shorthand(id) => self.string(id.name.as_js_str().as_bytes()),
            };
            self.write_pattern_target(target, |g| g.object_get(value, &key, span))?;
            excluded.push(key);
        }
        if let Some(target) = rest {
            self.write_pattern_target(target, |g| g.copy_data_properties(None, value, &excluded))?;
        }
        Ok(())
    }

    fn assign_object(
        &mut self,
        pattern: &ObjectAssignmentTarget<'_>,
        value: &str,
        origin: PatternOrigin<'_, '_>,
    ) -> Result<()> {
        let (key, has_default) = match pattern.properties.first() {
            Some(AssignmentTargetProperty::AssignmentTargetPropertyIdentifier(prop)) => (
                Some(prop.binding.name.as_str().to_owned()),
                prop.init.is_some(),
            ),
            Some(AssignmentTargetProperty::AssignmentTargetPropertyProperty(prop)) => (
                prop.name
                    .literal_name()
                    .and_then(|name| name.as_str().map(str::to_owned)),
                matches!(
                    prop.binding,
                    AssignmentTargetMaybeDefault::AssignmentTargetWithDefault(_)
                ) || prop
                    .binding
                    .as_assignment_target()
                    .is_some_and(|p| p.as_member_expression().is_some()),
            ),
            None => (None, false),
        };
        let property_load = key.is_some()
            && (has_default || matches!(origin, PatternOrigin::Nested))
            || pattern.properties.is_empty()
                && pattern
                    .rest
                    .as_ref()
                    .is_some_and(|p| p.target.as_member_expression().is_some());
        self.require_object_coercible(value, origin, key.as_deref(), property_load);
        let properties = pattern.properties.iter().map(|prop| match prop {
            AssignmentTargetProperty::AssignmentTargetPropertyIdentifier(prop) => (
                PatternKey::Shorthand(&prop.binding),
                PatternTarget::Identifier(&prop.binding, prop.init.as_ref()),
                prop.span,
            ),
            AssignmentTargetProperty::AssignmentTargetPropertyProperty(prop) => (
                PatternKey::Property(&prop.name),
                PatternTarget::from(&prop.binding),
                prop.span,
            ),
        });
        let rest = pattern
            .rest
            .as_ref()
            .map(|rest| PatternTarget::assignment(&rest.target, None));
        self.object_pattern(value, properties, rest)
    }
}
