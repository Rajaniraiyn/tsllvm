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
        let mut object = self.op("dyn.object.new".into());
        self.flow.new_object(self.value_flow(&object));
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
                self.line(format!("dyn.home.set {value}, {object}"));
            }
            if mode == 0 {
                self.record_property_write(&object, &key, &value);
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
            let op = format!("dyn.object.define {object}, {key}, {value}, {mode}");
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
        match member {
            MemberExpression::StaticMemberExpression(m) if !m.optional => {
                let name = m.property.name.as_js_str().as_bytes();
                if matches!(m.object, Expression::Super(_)) {
                    return self.super_reference(m.span, None, name);
                }
                self.check_intrinsic_member(m)?;
                let receiver = self.expr(&m.object)?;
                let key = self.string(name);
                Ok(PropertyReference::ordinary(receiver, key))
            }
            MemberExpression::ComputedMemberExpression(m) if !m.optional => {
                if let Expression::StringLiteral(key) = unwrap(&m.expression)
                    && let Some(name) = key.value.as_str()
                {
                    self.check_atomics_member(&m.object, name, m.span)?;
                }
                if matches!(m.object, Expression::Super(_)) {
                    return self.super_reference(m.span, Some(&m.expression), b"");
                }
                let receiver = self.expr(&m.object)?;
                let key = self.expr(&m.expression)?;
                Ok(PropertyReference::ordinary(receiver, key))
            }
            MemberExpression::PrivateFieldExpression(m) if !m.optional => self.private_reference(m),
            _ => unsupported(member.span(), "optional property access"),
        }
    }

    pub(super) fn object_get(&mut self, receiver: &str, key: &str, span: Span) -> String {
        self.object_get_for_call(receiver, key, span, None)
    }

    pub(super) fn object_get_for_call(
        &mut self,
        receiver: &str,
        key: &str,
        span: Span,
        intrinsic: Option<usize>,
    ) -> String {
        let prediction = self
            .m
            .hints
            .property(span)
            .filter(|_| self.constant_strings.contains_key(key));
        let result = self.checked_object_op(match intrinsic {
            Some(id) => format!("dyn.array.method {receiver}, {key}, {id}"),
            None => {
                let attrs = if let Some(hint) = prediction {
                    let readonly = if hint.readonly { ", readonly_hint" } else { "" };
                    format!(" {{hinted_slot = {} : i64{readonly}}}", hint.slot)
                } else if let Some(hint) = self.m.hints.element(span) {
                    format!(" {{hinted_elements = {} : i64}}", hint.kind)
                } else {
                    String::new()
                };
                format!("dyn.object.get {receiver}, {key}{attrs}")
            }
        });
        let name = self.constant_strings.get(key).map(Vec::as_slice);
        self.flow.read_property(
            name,
            self.value_flow(receiver),
            self.value_flow(&result),
            span,
        );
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
            "dyn.object.set {receiver}, {key}, {value}, {strict}"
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
        let kind = match op {
            AssignmentOperator::Addition => "add",
            AssignmentOperator::Subtraction => "sub",
            AssignmentOperator::Multiplication => "mul",
            AssignmentOperator::Division => "div",
            AssignmentOperator::Remainder => "mod",
            AssignmentOperator::Exponential => "exp",
            AssignmentOperator::BitwiseAnd => "bitand",
            AssignmentOperator::BitwiseOR => "bitor",
            AssignmentOperator::BitwiseXOR => "bitxor",
            AssignmentOperator::ShiftLeft => "shl",
            AssignmentOperator::ShiftRight => "sar",
            AssignmentOperator::ShiftRightZeroFill => "shr",
            _ => unreachable!(),
        };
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
        let old = self.unary("tonumeric", &current);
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
                    Ok(g.bounded("dyn.bool true".into(), 4))
                },
                |g, fallback| g.delete_ident(id, fallback),
            );
        }
        self.expr(operand)?;
        Ok(self.bounded("dyn.bool true".into(), 4))
    }

    fn delete_ident(&mut self, id: &IdentifierReference<'_>, fallback: Fallback) -> Result<String> {
        if matches!(fallback, Fallback::Binding(_)) {
            return Ok(self.bounded("dyn.bool false".into(), 5));
        }
        if matches!(fallback, Fallback::Realm) {
            let global = self.realm_global();
            let key = self.string(id.name.as_bytes());
            return Ok(self.checked_object_op(format!("dyn.object.delete {global}, {key}, 0")));
        }
        if self.m.host_script() && self.symbol(id).is_none() {
            let key = self.string(id.name.as_bytes());
            return Ok(self.native_intrinsic_call(
                crate::intrinsic_registry::internal_intrinsic("script_delete_global"),
                &[key],
            ));
        }
        if self.script_global(id).is_some() {
            return Ok(self.bounded("dyn.bool false".into(), 5));
        }
        if self.symbol(id).is_none()
            && self.m.is_commonjs()
            && commonjs::PARAMS.contains(&id.name.as_str())
        {
            return Ok(self.bounded("dyn.bool false".into(), 5));
        }
        if self.symbol(id).is_none() && intrinsics::realm_binding(id.name.as_str()) {
            let global = self.realm_global();
            let key = self.string(id.name.as_bytes());
            return Ok(self.checked_object_op(format!("dyn.object.delete {global}, {key}, 0")));
        }
        if self.symbol(id).is_none() && is_host_global(id.name.as_str()) {
            return unsupported(id.span, "deleting a global property");
        }
        if (self.symbol(id).is_none() && self.reads_realm_globals()
            || self
                .symbol(id)
                .is_some_and(|sym| self.eval_global_name(sym).is_some()))
            && !(id.name == "arguments" && self.arguments.is_some())
        {
            let key = self.string(id.name.as_bytes());
            return Ok(self.native_intrinsic_call(
                crate::intrinsic_registry::internal_intrinsic("script_delete_global"),
                &[key],
            ));
        }
        let deleted = self.symbol(id).is_none()
            && !(id.name == "arguments" && self.arguments.is_some())
            && !matches!(id.name.as_str(), "undefined" | "NaN" | "Infinity");
        Ok(self.bounded(format!("dyn.bool {deleted}"), 5))
    }

    pub(super) fn observe_console_arguments(&mut self, values: &[String], args: &[Argument<'_>]) {
        for (value, arg) in values.iter().zip(args) {
            self.flow.print(self.value_flow(value), arg.span());
        }
        let Some(format) = values
            .first()
            .and_then(|value| self.constant_strings.get(value))
        else {
            for (value, arg) in values.iter().zip(args).skip(1) {
                self.flow.hidden_format(self.value_flow(value), arg.span());
            }
            return;
        };
        let mut position = 1;
        let mut bytes = format.iter().copied();
        while let Some(byte) = bytes.next() {
            if byte != b'%' {
                continue;
            }
            let Some(specifier) = bytes.next() else {
                break;
            };
            if position == values.len() {
                break;
            }
            if specifier == b'o' {
                self.flow
                    .hidden_format(self.value_flow(&values[position]), args[position].span());
            }
            if matches!(specifier, b'd' | b'i' | b'f' | b'j') {
                self.flow
                    .object_format(self.value_flow(&values[position]), args[position].span());
            }
            if matches!(
                specifier,
                b'd' | b'i' | b'f' | b'j' | b's' | b'o' | b'O' | b'c'
            ) {
                position += 1;
            }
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
        if iterators::has_spread(&new.arguments) {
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
        let iter = self.op(format!("dyn.for_in {value}"));
        let next = self.block();
        let body = self.block();
        let exit = self.block();
        self.start(&next);
        let key = self.op(format!("dyn.for_in.next {iter}"));
        if self.m.linked.is_some() {
            self.check_builtin_exception(&key);
        }
        self.flow.seed(self.value_flow(&key), Fact::Primitive);
        let done = self.op(format!("dyn.is_nullish {key}"));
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
