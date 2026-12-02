//! Expression lowering and calls.

use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn expr(&mut self, e: &Expression<'_>) -> Result<String> {
        self.with_span(e.span(), |g| g.expr_at(e))
    }

    fn expr_at(&mut self, e: &Expression<'_>) -> Result<String> {
        match e {
            Expression::RegExpLiteral(literal) => self.regexp_literal(literal),
            Expression::NumericLiteral(n) => Ok(self.number(n.value)),
            Expression::BigIntLiteral(n) => Ok(self.bigint_literal(n)),
            Expression::StringLiteral(s) => Ok(self.string(s.value.as_bytes())),
            Expression::BooleanLiteral(b) => Ok(self.bounded(format!("dyn.bool {}", b.value), 5)),
            Expression::NullLiteral(_) => Ok(self.bounded("dyn.null".into(), 4)),
            Expression::Identifier(id) => {
                let value = self.read_ident(id)?;
                Ok(self.hint_value(value, id.span))
            }
            Expression::ThisExpression(t) => self.this_value(t.span),
            Expression::NewTarget(_) => Ok("%new_target".into()),
            Expression::ClassExpression(class) => self.class_value(class, ""),
            Expression::PrivateInExpression(expr) => self.private_in(expr),
            Expression::ArrayExpression(a) => self.array_literal(a),
            Expression::ObjectExpression(o) => self.object_literal(o),
            Expression::StaticMemberExpression(_)
            | Expression::ComputedMemberExpression(_)
            | Expression::PrivateFieldExpression(_) => {
                let member = e.as_member_expression().unwrap();
                if let Some(value) = self.fold_json_member(member) {
                    return Ok(value);
                }
                if let Some(value) = self.linked_member(member)? {
                    return Ok(value);
                }
                if let Some(value) = self.intl_function_value(member)? {
                    return Ok(value);
                }
                let reference = self.member_reference(member)?;
                Ok(self.get_reference(&reference, member.span()))
            }
            Expression::NewExpression(n) => self.construct(n),
            Expression::ParenthesizedExpression(p) => self.expr(&p.expression),
            Expression::TSAsExpression(t) => self.expr(&t.expression),
            Expression::TSSatisfiesExpression(t) => self.expr(&t.expression),
            Expression::TSNonNullExpression(t) => self.expr(&t.expression),
            Expression::TSTypeAssertion(t) => self.expr(&t.expression),
            Expression::TSInstantiationExpression(t) => self.expr(&t.expression),
            Expression::SequenceExpression(s) => {
                let mut last = None;
                for x in &s.expressions {
                    last = Some(self.expr(x)?);
                }
                Ok(last.expect("non-empty"))
            }
            Expression::TemplateLiteral(t) => self.template(t),
            Expression::TaggedTemplateExpression(t) => self.tagged_template(t),
            Expression::ChainExpression(chain) => self.chain_value(chain),
            Expression::BinaryExpression(b) => {
                let kind = match b.operator {
                    BinaryOperator::Equality => "eq",
                    BinaryOperator::Inequality => "ne",
                    BinaryOperator::StrictEquality => "seq",
                    BinaryOperator::StrictInequality => "sne",
                    BinaryOperator::LessThan => "lt",
                    BinaryOperator::LessEqualThan => "le",
                    BinaryOperator::GreaterThan => "gt",
                    BinaryOperator::GreaterEqualThan => "ge",
                    BinaryOperator::Addition => "add",
                    BinaryOperator::Subtraction => "sub",
                    BinaryOperator::Multiplication => "mul",
                    BinaryOperator::Division => "div",
                    BinaryOperator::Remainder => "mod",
                    BinaryOperator::Exponential => "exp",
                    BinaryOperator::ShiftLeft => "shl",
                    BinaryOperator::ShiftRight => "sar",
                    BinaryOperator::ShiftRightZeroFill => "shr",
                    BinaryOperator::BitwiseOR => "bitor",
                    BinaryOperator::BitwiseXOR => "bitxor",
                    BinaryOperator::BitwiseAnd => "bitand",
                    BinaryOperator::In => "object.has",
                    BinaryOperator::Instanceof => "instanceof",
                };
                let l = self.expr(&b.left)?;
                let r = self.expr(&b.right)?;
                if matches!(b.operator, BinaryOperator::In | BinaryOperator::Instanceof) {
                    return Ok(self.checked_object_op(format!("dyn.{kind} {l}, {r}")));
                }
                if self.should_specialize_sub(kind, &b.left, &b.right) {
                    self.hinted_sub(&l, &r)
                } else {
                    Ok(self.binary(kind, &l, &r))
                }
            }
            Expression::LogicalExpression(l) => {
                if let Some(selected) = literal_short_circuit(l) {
                    if std::ptr::eq(selected, &l.left) {
                        self.flow.discard_span(self.body_id, l.right.span());
                    }
                    return self.expr(selected);
                }
                let lhs = self.expr(&l.left)?;
                self.short_circuit(l.operator, &lhs, |g| g.expr(&l.right))
            }
            Expression::ConditionalExpression(c) => {
                if let Some(condition) = self.static_condition(&c.test) {
                    let (selected, discarded) = if condition {
                        (&c.consequent, &c.alternate)
                    } else {
                        (&c.alternate, &c.consequent)
                    };
                    self.flow.discard_span(self.body_id, discarded.span());
                    return self.expr(selected);
                }
                let t = self.expr(&c.test)?;
                let cond = self.truthy(&t);
                let yes = self.block();
                let no = self.block();
                let join = self.block();
                self.term(format!("cf.cond_br {cond}, {yes}, {no}"));
                self.start(&yes);
                let a = self.expr(&c.consequent)?;
                self.term(format!("cf.br {join}({a} : !dyn.value)"));
                self.start(&no);
                let b = self.expr(&c.alternate)?;
                self.term(format!("cf.br {join}({b} : !dyn.value)"));
                let result = self.start_with_arg(&join);
                self.flow
                    .connect(self.value_flow(&a), self.value_flow(&result));
                self.flow
                    .connect(self.value_flow(&b), self.value_flow(&result));
                Ok(result)
            }
            Expression::UnaryExpression(u) => self.unary_expr(u),
            Expression::UpdateExpression(u) => {
                if let Some(member) = u.argument.as_member_expression() {
                    return self.update_property(member, u.operator, u.prefix);
                }
                let SimpleAssignmentTarget::AssignmentTargetIdentifier(id) = &u.argument else {
                    return unsupported(u.span, "updating a property");
                };
                let old = self.read_ident(id)?;
                let old = self.unary("tonumeric", &old);
                let new = self.numeric_update(u.operator, &old);
                self.write_ident(id, &new)?;
                Ok(if u.prefix { new } else { old })
            }
            Expression::AssignmentExpression(a) => self.assign(a),
            Expression::AwaitExpression(node) => self.await_expression(node),
            Expression::YieldExpression(node) => self.yield_expression(node),
            Expression::CallExpression(c) => {
                let value = self.call(c)?;
                Ok(self.hint_value(value, c.span))
            }
            Expression::ImportMeta(_) => unsupported(e.span(), "import.meta escaping as a value"),
            Expression::ImportExpression(import) => self.dynamic_import(import),
            Expression::FunctionExpression(_) | Expression::ArrowFunctionExpression(_) => {
                self.named_expr(e, "")
            }
            other => unsupported(other.span(), expression_name(other)),
        }
    }

    fn template(&mut self, t: &TemplateLiteral<'_>) -> Result<String> {
        let cooked = |q: &TemplateElement<'_>| q.value.cooked.map(|c| c.as_bytes().to_vec());
        let first = cooked(&t.quasis[0]).ok_or(CompileError {
            span: t.span,
            message: "invalid escape in template".into(),
        })?;
        let mut acc = self.string(&first);
        for (i, e) in t.expressions.iter().enumerate() {
            let v = self.expr(e)?;
            let s = self.unary("tostring", &v);
            acc = self.binary("add", &acc, &s);
            let q = cooked(&t.quasis[i + 1]).unwrap_or_default();
            if !q.is_empty() {
                let qs = self.string(&q);
                acc = self.binary("add", &acc, &qs);
            }
        }
        Ok(acc)
    }

    pub(super) fn call(&mut self, c: &CallExpression<'_>) -> Result<String> {
        self.with_span(c.span(), |g| g.call_at(c))
    }

    fn call_at(&mut self, c: &CallExpression<'_>) -> Result<String> {
        if let Some(value) = self.require_call(c, true)? {
            return Ok(value);
        }
        if c.optional {
            return unsupported(c.span, "optional calls");
        }
        let callee = unwrap(&c.callee);
        if matches!(callee, Expression::Super(_)) {
            return self.super_call(c);
        }
        self.register_test262_script(c)?;
        if let Some(result) = self.call_ffi(c)? {
            return Ok(result);
        }
        if let Some(result) = self.intl_call(c)? {
            return Ok(result);
        }
        if has_spread(&c.arguments) {
            let (value, receiver, _) =
                self.evaluate_call_target(callee, calls::CallTargetUse::Property(callee.span()))?;
            return self.call_spread_target(c, callee, &value, &receiver);
        }
        if let Some(result) = self.call_registered(c)? {
            return Ok(result);
        }

        if let Some(result) = self.direct_call(c, callee)? {
            return Ok(result);
        }

        let (value, receiver, intrinsic) =
            self.evaluate_call_target(callee, calls::CallTargetUse::Call)?;
        self.call_evaluated(c, callee, &value, &receiver, intrinsic)
    }

    pub(super) fn call_evaluated(
        &mut self,
        c: &CallExpression<'_>,
        callee: &Expression<'_>,
        value: &str,
        receiver: &str,
        intrinsic: Option<usize>,
    ) -> Result<String> {
        let args = self.call_arguments(&c.arguments)?;
        if let Some(result) = self.call_dynamic_forwarder(c, value, receiver, &args)? {
            return Ok(result);
        }
        if let Some(result) = self.call_eval(c, value, receiver, &args)? {
            return Ok(result);
        }
        if let Some(result) =
            self.call_dynamic_alias(callee, value, Some(receiver), &c.arguments, &args, c.span)?
        {
            return Ok(result);
        }
        let Some(id) = intrinsic else {
            return Ok(self.checked_value_call(callee, value, Some(receiver), &args, c.span));
        };
        let label = self.callee_label(callee);
        let args_text = args.join(", ");
        let result = self.op(format!(
            "dyn.array.invoke {value}, {receiver}({args_text}) {label}, {id}"
        ));
        self.check_call(&result, None, value, Some(&args), c.span);
        Ok(result)
    }
}

fn expression_name(e: &Expression<'_>) -> &'static str {
    match e {
        Expression::ObjectExpression(_) => "object literals",
        Expression::ArrayExpression(_) => "array literals",
        Expression::BigIntLiteral(_) => "BigInt",
        Expression::RegExpLiteral(_) => "regular expressions",
        Expression::ClassExpression(_) => "classes",
        Expression::NewExpression(_) => "`new`",
        Expression::ThisExpression(_) => "`this`",
        Expression::ChainExpression(_) => "optional chaining",
        Expression::StaticMemberExpression(_)
        | Expression::ComputedMemberExpression(_)
        | Expression::PrivateFieldExpression(_) => "property access",
        _ => "this expression",
    }
}
