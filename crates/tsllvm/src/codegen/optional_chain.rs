use super::*;

enum Operand {
    Value(String),
    Property(PropertyReference),
    CallTarget(String, String),
}

#[derive(Clone, Copy)]
enum ChainUse {
    Value,
    Call,
    Delete,
}

fn continues_chain(expression: &Expression<'_>) -> bool {
    // A nested ChainExpression has its own short-circuit destination.
    let expression = unwrap(expression);
    if let Some(member) = expression.as_member_expression() {
        return member.optional() || continues_chain(member.object());
    }
    match expression {
        Expression::CallExpression(call) => call.optional || continues_chain(&call.callee),
        _ => false,
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn chain_value(&mut self, chain: &ChainExpression<'_>) -> Result<String> {
        self.compile_chain(chain, ChainUse::Value)
            .map(|(value, _)| value)
    }

    pub(super) fn chain_call_target(
        &mut self,
        chain: &ChainExpression<'_>,
    ) -> Result<(String, String)> {
        let (value, receiver) = self.compile_chain(chain, ChainUse::Call)?;
        Ok((value, receiver.expect("chain call receiver")))
    }

    pub(super) fn chain_delete(&mut self, chain: &ChainExpression<'_>) -> Result<String> {
        self.compile_chain(chain, ChainUse::Delete)
            .map(|(value, _)| value)
    }

    fn compile_chain(
        &mut self,
        chain: &ChainExpression<'_>,
        use_: ChainUse,
    ) -> Result<(String, Option<String>)> {
        let short = self.block();
        let join = self.block();
        let operand = match &chain.expression {
            ChainElement::CallExpression(call) => Operand::Value(self.chain_call(call, &short)?),
            ChainElement::TSNonNullExpression(assertion) => {
                self.chain_operand(&assertion.expression, &short)?
            }
            member => {
                let member = member.to_member_expression();
                if matches!(use_, ChainUse::Delete) {
                    self.chain_member(member, &short)?
                } else {
                    self.chain_member_read(member, &short)?
                }
            }
        };
        let (value, receiver) = match use_ {
            ChainUse::Value => (self.chain_read(operand, chain.span), None),
            ChainUse::Call => {
                let (value, receiver) = self.chain_invocation(operand, chain.span);
                (value, Some(receiver))
            }
            ChainUse::Delete => {
                let result = match operand {
                    Operand::Property(reference) => self.delete_reference(&reference),
                    _ => self.bounded("dyn.bool true".into(), 4),
                };
                (result, None)
            }
        };
        if let Some(receiver) = &receiver {
            self.term(format!(
                "cf.br {join}({value}, {receiver} : !dyn.value, !dyn.value)"
            ));
        } else {
            self.term(format!("cf.br {join}({value} : !dyn.value)"));
        }
        self.start(&short);
        let short_value = match use_ {
            ChainUse::Delete => self.bounded("dyn.bool true".into(), 4),
            _ => self.undefined(),
        };
        if let Some(receiver) = receiver {
            self.term(format!(
                "cf.br {join}({short_value}, {short_value} : !dyn.value, !dyn.value)"
            ));
            let result = self.val();
            let receiver_result = self.val();
            self.start(&format!(
                "{join}({result}: !dyn.value, {receiver_result}: !dyn.value)"
            ));
            self.flow
                .connect(self.value_flow(&value), self.value_flow(&result));
            self.flow.connect(
                self.value_flow(&receiver),
                self.value_flow(&receiver_result),
            );
            Ok((result, Some(receiver_result)))
        } else {
            self.term(format!("cf.br {join}({short_value} : !dyn.value)"));
            let result = self.start_with_arg(&join);
            self.flow
                .connect(self.value_flow(&value), self.value_flow(&result));
            Ok((result, None))
        }
    }

    fn chain_operand(&mut self, expression: &Expression<'_>, short: &str) -> Result<Operand> {
        let expression = unwrap(expression);
        if let Some(member) = expression.as_member_expression() {
            return self.chain_member_read(member, short);
        }
        Ok(match expression {
            Expression::ChainExpression(chain) => {
                let (value, receiver) = self.chain_call_target(chain)?;
                Operand::CallTarget(value, receiver)
            }
            Expression::CallExpression(call) if continues_chain(expression) => {
                Operand::Value(self.chain_call(call, short)?)
            }
            expression => Operand::Value(self.expr(expression)?),
        })
    }

    fn chain_member_read(&mut self, member: &MemberExpression<'_>, short: &str) -> Result<Operand> {
        if self.intl_named_member(member).is_some()
            && let Some(value) = self.intl_function_value(member)?
        {
            return Ok(Operand::CallTarget(value, self.undefined()));
        }
        self.chain_member(member, short)
    }

    fn chain_member(&mut self, member: &MemberExpression<'_>, short: &str) -> Result<Operand> {
        self.check_intl_namespace_reference(member)?;
        if !member.optional() && !continues_chain(member.object()) {
            return if let Some(value) = self.linked_member(member)? {
                Ok(Operand::CallTarget(value, self.linked_receiver(member)?))
            } else {
                self.member_reference(member).map(Operand::Property)
            };
        }
        let base = self.chain_operand(member.object(), short)?;
        let receiver = self.chain_read(base, member.object().span());
        if member.optional() {
            self.chain_guard(&receiver, short);
        }
        let reference = match member {
            MemberExpression::StaticMemberExpression(member) => {
                self.check_intrinsic_member(member)?;
                let key = self.string(member.property.name.as_js_str().as_bytes());
                PropertyReference::ordinary(receiver, key)
            }
            MemberExpression::ComputedMemberExpression(member) => {
                if let Expression::StringLiteral(key) = unwrap(&member.expression)
                    && let Some(name) = key.value.as_str()
                {
                    self.check_atomics_member(&member.object, name, member.span)?;
                }
                let key = self.expr(&member.expression)?;
                PropertyReference::ordinary(receiver, key)
            }
            MemberExpression::PrivateFieldExpression(member) => {
                self.private_reference_at(receiver, &member.field)?
            }
        };
        Ok(Operand::Property(reference))
    }

    fn chain_call(&mut self, call: &CallExpression<'_>, short: &str) -> Result<String> {
        let callee = unwrap(&call.callee);
        let target = self.chain_operand(callee, short)?;
        let (value, receiver) = self.chain_invocation(target, callee.span());
        if call.optional {
            self.chain_guard(&value, short);
        }
        self.register_test262_script(call)?;
        if iterators::has_spread(&call.arguments) {
            return self.call_spread_target(call, callee, &value, &receiver);
        }
        self.call_evaluated(call, callee, &value, &receiver, None)
    }

    fn chain_guard(&mut self, value: &str, short: &str) {
        let nullish = self.op(format!("dyn.is_nullish {value}"));
        let proceed = self.block();
        self.term(format!("cf.cond_br {nullish}, {short}, {proceed}"));
        self.start(&proceed);
    }

    fn chain_read(&mut self, operand: Operand, span: Span) -> String {
        match operand {
            Operand::Value(value) | Operand::CallTarget(value, _) => value,
            Operand::Property(property) => self.get_reference(&property, span),
        }
    }

    fn chain_invocation(&mut self, operand: Operand, span: Span) -> (String, String) {
        match operand {
            Operand::CallTarget(value, receiver) => (value, receiver),
            Operand::Value(value) => (value, self.undefined()),
            Operand::Property(property) => (self.get_reference(&property, span), property.receiver),
        }
    }
}
