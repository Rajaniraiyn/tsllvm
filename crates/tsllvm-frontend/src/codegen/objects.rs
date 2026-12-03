use super::*;

pub(super) fn literal_member_key<'a>(
    member: &'a MemberExpression<'a>,
) -> Option<(&'a Expression<'a>, &'a str)> {
    match member {
        MemberExpression::StaticMemberExpression(member) if !member.optional => {
            Some((&member.object, member.property.name.as_str()))
        }
        MemberExpression::ComputedMemberExpression(member) if !member.optional => {
            let Expression::StringLiteral(key) = unwrap(&member.expression) else {
                return None;
            };
            Some((&member.object, key.value.as_str()?))
        }
        _ => None,
    }
}

impl FnInfo<'_> {
    pub(super) fn takes_receiver(&self) -> bool {
        self.uses_this
            && !self.lexical_function()
            && !self.class.derived
            && !matches!(self.node, FunctionNode::Script)
    }

    pub(super) fn captures_this(&self) -> bool {
        self.uses_this && matches!(self.node, FunctionNode::Arrow(_))
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn checked_object_op(&mut self, op: String) -> String {
        let result = self.op(op);
        self.check_builtin_exception(&result);
        result
    }

    pub(super) fn object_literal(&mut self, literal: &ObjectExpression<'_>) -> Result<String> {
        let mut object = self.op(dyn_op_name!(ObjectNew).into());
        self.flow.new_object(self.value_flow(&object));
        let private = (!self.m.test262_host)
            .then(|| {
                self.m
                    .private_properties
                    .literals
                    .get(&literal.span.start)
                    .copied()
            })
            .flatten();
        for prop in &literal.properties {
            let ObjectPropertyKind::ObjectProperty(prop) = prop else {
                let ObjectPropertyKind::SpreadProperty(spread) = prop else {
                    unreachable!()
                };
                let source = self.expr(&spread.argument)?;
                object = self.copy_data_properties(Some(&object), &source, &[]);
                continue;
            };
            let proto = prop.kind == PropertyKind::Init
                && !prop.shorthand
                && !prop.method
                && prop.key.is_specific_literal_name("__proto__");
            let key = self.static_or_computed_key(&prop.key)?;
            let mode = match prop.kind {
                PropertyKind::Init => u8::from(proto),
                PropertyKind::Get => 2,
                PropertyKind::Set => 3,
            };
            let anonymous = match unwrap(&prop.value) {
                Expression::FunctionExpression(f) => f.id.is_none(),
                Expression::ArrowFunctionExpression(_) => true,
                _ => false,
            };
            let infer_name = !proto && anonymous;
            let value = if !proto
                && let Expression::ClassExpression(class) = unwrap(&prop.value)
                && class.id.is_none()
            {
                self.named_class_value(class, &key)?
            } else {
                self.expr(&prop.value)?
            };
            if (prop.method || prop.kind != PropertyKind::Init)
                && let Some(&target) = self.m.closures.expressions.get(&prop.value.span().start)
                && self.m.fns[target].class.home
            {
                self.line(format!(
                    "{dyn_op_home_set} {value}, {object}",
                    dyn_op_home_set = crate::dyn_ops::DynOp::HomeSet
                ));
            }
            if mode == 0 {
                if let Some(symbol) = private {
                    let property = Flow::PrivateProperty(
                        self.m.function_base,
                        symbol,
                        self.constant_strings[&key].clone(),
                    );
                    self.flow.write_private_property(
                        property,
                        self.value_flow(&object),
                        self.value_flow(&value),
                    );
                } else {
                    self.record_property_write(&object, &key, &value);
                }
            } else if mode == 2 {
                let target = self.m.closures.expressions[&prop.value.span().start];
                let name = self.constant_strings.get(&key).map(Vec::as_slice);
                self.flow.write_property(
                    name,
                    Some(self.value_flow(&object)),
                    Flow::Result(self.function_id(target)),
                );
            }
            let mode = mode | (u8::from(infer_name) << 2);
            let op = format!(
                "{dyn_op_object_define} {object}, {key}, {value}, {mode}",
                dyn_op_object_define = crate::dyn_ops::DynOp::ObjectDefine
            );
            let defined = if mode >= 6 {
                self.checked_object_op(op)
            } else {
                self.op(op)
            };
            self.flow
                .connect(self.value_flow(&object), self.value_flow(&defined));
            object = defined;
        }
        Ok(object)
    }

    pub(super) fn member_reference(
        &mut self,
        member: &MemberExpression<'_>,
    ) -> Result<PropertyReference> {
        self.check_intl_namespace_reference(member)?;
        if member.optional() {
            return unsupported(member.span(), "optional property access");
        }
        match member {
            MemberExpression::StaticMemberExpression(member) => {
                if matches!(member.object, Expression::Super(_)) {
                    return self.super_reference(
                        member.span,
                        None,
                        member.property.name.as_js_str().as_bytes(),
                    );
                }
                self.check_intrinsic_member(member)?;
            }
            MemberExpression::ComputedMemberExpression(member)
                if matches!(member.object, Expression::Super(_)) =>
            {
                return self.super_reference(member.span, Some(&member.expression), b"");
            }
            _ => {}
        }
        let receiver = self.expr(member.object())?;
        self.member_reference_at(member, receiver)
    }

    pub(super) fn object_get(&mut self, receiver: &str, key: &str, span: Span) -> String {
        self.object_get_for_call(receiver, key, span, span, None)
    }

    pub(super) fn object_get_for_call(
        &mut self,
        receiver: &str,
        key: &str,
        span: Span,
        stack_site: Span,
        intrinsic: Option<usize>,
    ) -> String {
        let prediction = self
            .m
            .hints
            .property(span)
            .filter(|_| self.constant_strings.contains_key(key));
        let op = match intrinsic {
            Some(id) => format!(
                "{dyn_op_array_method} {receiver}, {key}, {id}",
                dyn_op_array_method = crate::dyn_ops::DynOp::ArrayMethod
            ),
            None => {
                let attrs = if let Some(hint) = prediction {
                    let readonly = if hint.readonly { ", readonly_hint" } else { "" };
                    format!(" {{hinted_slot = {} : i64{readonly}}}", hint.slot)
                } else if let Some(hint) = self.m.hints.element(span) {
                    format!(" {{hinted_elements = {} : i64}}", hint.kind)
                } else {
                    String::new()
                };
                format!(
                    "{dyn_op_object_get} {receiver}, {key}{attrs}",
                    dyn_op_object_get = crate::dyn_ops::DynOp::ObjectGet
                )
            }
        };
        let result = self.scoped_site_op(op, stack_site);
        self.check_builtin_exception(&result);
        let name = self.constant_strings.get(key).map(Vec::as_slice);
        if let Some(name) = name
            && !self.m.test262_host
            && let Some(&symbol) = self.m.private_properties.reads.get(&(span.start, span.end))
        {
            self.flow.connect(
                Flow::PrivateProperty(self.m.function_base, symbol, name.to_vec()),
                self.value_flow(&result),
            );
        } else {
            self.flow
                .read_property(name, self.value_flow(receiver), self.value_flow(&result));
        }
        result
    }

    pub(super) fn record_property_write(&mut self, receiver: &str, key: &str, value: &str) {
        let name = self.constant_strings.get(key).map(Vec::as_slice);
        self.flow.write_property(
            name,
            Some(self.value_flow(receiver)),
            self.value_flow(value),
        );
    }

    pub(super) fn object_set(&mut self, receiver: &str, key: &str, value: &str) -> String {
        let strict = u8::from(self.strict());
        self.record_property_write(receiver, key, value);
        let result = self.checked_object_op(format!(
            "{dyn_op_object_set} {receiver}, {key}, {value}, {strict}",
            dyn_op_object_set = crate::dyn_ops::DynOp::ObjectSet
        ));
        self.flow
            .connect(self.value_flow(value), self.value_flow(&result));
        result
    }

    pub(super) fn assign_property(
        &mut self,
        member: &MemberExpression<'_>,
        op: AssignmentOperator,
        right: &Expression<'_>,
    ) -> Result<String> {
        let reference = self.member_reference(member)?;
        if op == AssignmentOperator::Assign {
            let value = self.expr(right)?;
            return Ok(self.set_reference(&reference, &value));
        }
        let old = self.get_reference(&reference, member.span());
        let kind = match op {
            AssignmentOperator::LogicalAnd => Some(LogicalOperator::And),
            AssignmentOperator::LogicalOr => Some(LogicalOperator::Or),
            AssignmentOperator::LogicalNullish => Some(LogicalOperator::Coalesce),
            _ => None,
        };
        if let Some(kind) = kind {
            return self.short_circuit(kind, &old, |g| {
                let value = g.expr(right)?;
                Ok(g.set_reference(&reference, &value))
            });
        }
        let kind = BinOp::from(op.to_binary_operator().expect("compound assignment"));
        let rhs = self.expr(right)?;
        let value = self.binary(kind, &old, &rhs);
        Ok(self.set_reference(&reference, &value))
    }

    pub(super) fn update_property(
        &mut self,
        member: &MemberExpression<'_>,
        op: UpdateOperator,
        prefix: bool,
    ) -> Result<String> {
        let reference = self.member_reference(member)?;
        let current = self.get_reference(&reference, member.span());
        let old = self.unary(UnOp::ToNumeric, &current);
        let new = self.numeric_update(op, &old);
        self.set_reference(&reference, &new);
        Ok(if prefix { new } else { old })
    }

    pub(super) fn delete(&mut self, operand: &Expression<'_>) -> Result<String> {
        let operand = unwrap(operand);
        if let Expression::ChainExpression(chain) = operand {
            return self.chain_delete(chain);
        }
        if let Some(member) = operand.as_member_expression() {
            let reference = self.member_reference(member)?;
            return Ok(self.delete_reference(&reference));
        }
        if let Expression::Identifier(id) = operand {
            let plan = self.prepare_eval_reference(id);
            return plan.dispatch(
                self,
                |g, symbol, _| {
                    let absent = g.hole();
                    g.store_binding(symbol, &absent);
                    Ok(g.bounded(concat!(dyn_op_name!(Bool), " true").into(), 4))
                },
                |g, fallback| g.delete_ident(id, fallback),
            );
        }
        self.expr(operand)?;
        Ok(self.bounded(concat!(dyn_op_name!(Bool), " true").into(), 4))
    }

    fn delete_ident(&mut self, id: &IdentifierReference<'_>, fallback: Fallback) -> Result<String> {
        if matches!(fallback, Fallback::Binding(_)) {
            return Ok(self.bounded(concat!(dyn_op_name!(Bool), " false").into(), 5));
        }
        if self.symbol(id).is_none() && id.name == "arguments" && self.has_arguments_binding() {
            return Ok(self.bounded(concat!(dyn_op_name!(Bool), " false").into(), 5));
        }
        if matches!(fallback, Fallback::Realm) {
            let global = self.realm_global();
            let key = self.string(id.name.as_bytes());
            return Ok(self.checked_object_op(format!(
                "{dyn_op_object_delete} {global}, {key}, 0",
                dyn_op_object_delete = crate::dyn_ops::DynOp::ObjectDelete
            )));
        }
        if self.m.host_script() && self.symbol(id).is_none() {
            let key = self.string(id.name.as_bytes());
            return Ok(self.native_intrinsic_call(
                crate::intrinsic_registry::internal_intrinsic("script_delete_global"),
                &[key],
            ));
        }
        if self.script_global(id).is_some() {
            return Ok(self.bounded(concat!(dyn_op_name!(Bool), " false").into(), 5));
        }
        if self.symbol(id).is_none()
            && self.m.is_commonjs()
            && graph::commonjs::PARAMS.contains(&id.name.as_str())
        {
            return Ok(self.bounded(concat!(dyn_op_name!(Bool), " false").into(), 5));
        }
        if self.symbol(id).is_none() && realm_binding(id.name.as_str()) {
            let global = self.realm_global();
            let key = self.string(id.name.as_bytes());
            return Ok(self.checked_object_op(format!(
                "{dyn_op_object_delete} {global}, {key}, 0",
                dyn_op_object_delete = crate::dyn_ops::DynOp::ObjectDelete
            )));
        }
        if self.symbol(id).is_none() && is_host_global(id.name.as_str()) {
            return unsupported(id.span, "deleting a global property");
        }
        if self.symbol(id).is_none() && self.reads_realm_globals()
            || self
                .symbol(id)
                .is_some_and(|sym| self.eval_global_name(sym).is_some())
        {
            let key = self.string(id.name.as_bytes());
            return Ok(self.native_intrinsic_call(
                crate::intrinsic_registry::internal_intrinsic("script_delete_global"),
                &[key],
            ));
        }
        let deleted = self.symbol(id).is_none()
            && !matches!(id.name.as_str(), "undefined" | "NaN" | "Infinity");
        Ok(self.bounded(
            format!(
                "{dyn_op_bool} {deleted}",
                dyn_op_bool = crate::dyn_ops::DynOp::Bool
            ),
            5,
        ))
    }

    pub(super) fn observe_console_arguments(&mut self, values: &[String], args: &[Argument<'_>]) {
        for (value, arg) in values.iter().zip(args) {
            self.flow.print(self.value_flow(value), arg.span());
        }
        let format = values
            .first()
            .and_then(|value| self.constant_strings.get(value));
        for index in
            super::console_format::hidden_argument_indices(format.map(Vec::as_slice), values.len())
        {
            self.flow
                .hidden_format(self.value_flow(&values[index]), args[index].span());
        }
    }

    pub(super) fn callee_label(&self, expression: &Expression<'_>) -> String {
        let span = unwrap(expression).span();
        mlir_str(&self.m.source.as_bytes()[span.start as usize..span.end as usize])
    }

    pub(super) fn construct(&mut self, new: &NewExpression<'_>) -> Result<String> {
        if let Some(value) = self.private_number_constructor(new)? {
            return Ok(value);
        }
        if let Some(value) = self.construct_registered(new)? {
            return Ok(value);
        }
        let callee = self.expr(&new.callee)?;
        self.record_text_decoder_label(&callee, new);
        if has_spread(&new.arguments) {
            let list = self.spread_arguments(&new.arguments)?;
            if let Some(value) = self.call_dynamic_spread(
                &new.callee,
                &callee,
                None,
                &new.arguments,
                &list,
                new.span,
            )? {
                return Ok(value);
            }
            return Ok(self.invoke_spread(&new.callee, &callee, None, &list, new.span));
        }
        let args = self.call_arguments(&new.arguments)?;
        if let Some(result) =
            self.call_dynamic_alias(&new.callee, &callee, None, &new.arguments, &args, new.span)?
        {
            return Ok(result);
        }
        Ok(self.checked_value_call(&new.callee, &callee, None, &args, new.span))
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn for_in(&mut self, node: &ForInStatement<'_>, labels: Vec<String>) -> Result<()> {
        let declaration = if let ForStatementLeft::VariableDeclaration(d) = &node.left {
            let decl = &d.declarations[0];
            let lexical = d.kind != VariableDeclarationKind::Var;
            if decl.init.is_some() {
                if lexical
                    || self.strict()
                    || !matches!(decl.id, BindingPattern::BindingIdentifier(_))
                {
                    return unsupported(decl.span, "for-in declarations with an initializer");
                }
                self.var_decl(d)?;
            }
            if lexical {
                self.reset_pattern(&decl.id);
            }
            Some((&decl.id, lexical))
        } else {
            None
        };
        let value = self.expr(&node.right)?;
        let iter = self.op(format!(
            "{dyn_op_for_in} {value}",
            dyn_op_for_in = crate::dyn_ops::DynOp::ForIn
        ));
        let next = self.block();
        let body = self.block();
        let exit = self.block();
        self.start(&next);
        let key = self.op(format!(
            "{dyn_op_for_in_next} {iter}",
            dyn_op_for_in_next = crate::dyn_ops::DynOp::ForInNext
        ));
        if self.m.linked.is_some() {
            self.check_builtin_exception(&key);
        }
        self.flow.seed(self.value_flow(&key), Fact::Primitive);
        let done = self.op(format!(
            "{dyn_op_is_nullish} {key}",
            dyn_op_is_nullish = crate::dyn_ops::DynOp::IsNullish
        ));
        self.term(format!("cf.cond_br {done}, {exit}, {body}"));
        self.start(&body);
        if let Some((pattern, lexical)) = declaration {
            if lexical {
                self.reset_pattern(pattern);
            }
            self.bind_pattern(pattern, &key, PatternOrigin::Iteration)?;
        } else {
            self.assign_target(
                node.left.to_assignment_target(),
                &key,
                PatternOrigin::Iteration,
            )?;
        }
        self.loop_body(labels, &exit, &next, &node.body)?;
        self.jump(&next);
        self.start(&exit);
        Ok(())
    }
}
