use super::*;

pub(super) fn simple_parameters(params: &FormalParameters<'_>) -> bool {
    params.rest.is_none()
        && params.items.iter().all(|p| {
            p.initializer.is_none() && matches!(p.pattern, BindingPattern::BindingIdentifier(_))
        })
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
        if let Some(rest) = &params.rest {
            self.reset_pattern(&rest.rest.argument);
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
                "destructuring parameters",
                PatternOrigin::Parameter {
                    has_default: param.initializer.is_some(),
                },
            )?;
        }
        if let Some(rest) = &params.rest {
            let start = params.items.len();
            let array = self.checked_object_op(format!("dyn.rest %args, %argc, {start}"));
            self.flow.new_object(self.value_flow(&array));
            self.flow.seed(self.value_flow(&array), Fact::Array);
            self.flow.write_array_element(
                self.value_flow(&array),
                Flow::AllArguments(self.function_id(self.idx)),
            );
            self.bind_pattern(
                &rest.rest.argument,
                &array,
                "destructuring rest parameters",
                PatternOrigin::Nested,
            )?;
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
        let equal = self.binary("seq", input, &undefined);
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
        if matches!(key, PropertyKey::StaticBigIntLiteral(_)) {
            return unsupported(key.span(), "BigInt property keys");
        }
        if let Some(name) = key.literal_name() {
            return Ok(self.string(name.as_js_str().as_bytes()));
        }
        let Some(expr) = key.as_expression() else {
            return unsupported(key.span(), "this property key");
        };
        let value = self.expr(expr)?;
        Ok(self.checked_object_op(format!("dyn.property.key {value}")))
    }

    pub(super) fn bind_pattern(
        &mut self,
        pattern: &BindingPattern<'_>,
        value: &str,
        context: &str,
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
                self.bind_pattern(&p.left, &value, context, origin)?;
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
                let mut excluded = Vec::new();
                for prop in &p.properties {
                    let key = self.static_or_computed_key(&prop.key)?;
                    let item = self.object_get(value, &key, prop.span);
                    self.bind_pattern(&prop.value, &item, context, PatternOrigin::Nested)?;
                    excluded.push(key);
                }
                if let Some(rest) = &p.rest {
                    let copy = self.copy_data_properties(None, value, &excluded);
                    self.bind_pattern(&rest.argument, &copy, context, PatternOrigin::Nested)?;
                }
            }
            BindingPattern::ArrayPattern(p) => {
                self.with_pattern_iterator(value, origin, |compiler, record| {
                    for element in &p.elements {
                        let item = compiler.iterator_step(record, element.is_some());
                        if let Some(element) = element {
                            compiler.bind_pattern(
                                element,
                                &item,
                                context,
                                PatternOrigin::Nested,
                            )?;
                        }
                    }
                    if let Some(rest) = &p.rest {
                        let array = compiler.iterator_collect(record);
                        compiler.bind_pattern(
                            &rest.argument,
                            &array,
                            context,
                            PatternOrigin::Nested,
                        )?;
                    }
                    Ok(())
                })?;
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
                fresh = self.op("dyn.object.new".into());
                self.flow.new_object(self.value_flow(&fresh));
                &fresh
            }
        };
        let result = self.checked_object_op(format!(
            "dyn.object.copy_data_properties {target}, {source}({})",
            excluded.join(", ")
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
            _ => self.assign_target_from(target, None, |_, _| Ok(value.into())),
        }
    }

    // For a member target the reference (including the key expression) is
    // evaluated before getting the source property or running a default.
    fn assign_target_from(
        &mut self,
        target: &AssignmentTarget<'_>,
        init: Option<&Expression<'_>>,
        get: impl FnOnce(&mut Self, Option<&str>) -> Result<String>,
    ) -> Result<()> {
        let id = match target {
            AssignmentTarget::AssignmentTargetIdentifier(id) => Some(id),
            _ => None,
        };
        let member = target
            .as_member_expression()
            .map(|m| self.member_reference(m))
            .transpose()?;
        let name = id.map(|id| id.name.as_str());
        let value = get(self, name)?;
        let value = self.default_value(&value, init, name.unwrap_or(""))?;
        if let Some(id) = id {
            self.write_ident(id, &value)
        } else if let Some(reference) = member {
            self.set_reference(&reference, &value);
            Ok(())
        } else {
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
    }

    fn assign_array(
        &mut self,
        pattern: &ArrayAssignmentTarget<'_>,
        value: &str,
        origin: PatternOrigin<'_, '_>,
    ) -> Result<()> {
        self.with_pattern_iterator(value, origin, |compiler, record| {
            for element in &pattern.elements {
                let Some(element) = element else {
                    compiler.iterator_step(record, false);
                    continue;
                };
                let (target, init) = match element {
                    AssignmentTargetMaybeDefault::AssignmentTargetWithDefault(target) => {
                        (&target.binding, Some(&target.init))
                    }
                    target => (target.to_assignment_target(), None),
                };
                compiler.assign_target_from(target, init, |compiler, _| {
                    Ok(compiler.iterator_step(record, true))
                })?;
            }
            if let Some(rest) = &pattern.rest {
                compiler.assign_target_from(&rest.target, None, |compiler, _| {
                    Ok(compiler.iterator_collect(record))
                })?;
            }
            Ok(())
        })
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
        let mut excluded = Vec::new();
        for prop in &pattern.properties {
            let key = match prop {
                AssignmentTargetProperty::AssignmentTargetPropertyIdentifier(prop) => {
                    let key = self.string(prop.binding.name.as_js_str().as_bytes());
                    let item = self.object_get(value, &key, prop.span);
                    let item =
                        self.default_value(&item, prop.init.as_ref(), prop.binding.name.as_str())?;
                    self.write_ident(&prop.binding, &item)?;
                    key
                }
                AssignmentTargetProperty::AssignmentTargetPropertyProperty(prop) => {
                    let key = self.static_or_computed_key(&prop.name)?;
                    let (target, init) = match &prop.binding {
                        AssignmentTargetMaybeDefault::AssignmentTargetWithDefault(p) => {
                            (&p.binding, Some(&p.init))
                        }
                        target => (target.to_assignment_target(), None),
                    };
                    self.assign_target_from(target, init, |g, _| {
                        Ok(g.object_get(value, &key, prop.span))
                    })?;
                    key
                }
            };
            excluded.push(key);
        }
        if let Some(rest) = &pattern.rest {
            self.assign_target_from(&rest.target, None, |g, _| {
                Ok(g.copy_data_properties(None, value, &excluded))
            })?;
        }
        Ok(())
    }
}
