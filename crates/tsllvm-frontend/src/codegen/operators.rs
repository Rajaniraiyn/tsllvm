//! Operator lowering: binary, unary, logical and assignment expressions.

use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn binary(&mut self, kind: &str, a: &str, b: &str) -> String {
        let op = format!("dyn.binary {kind} {a}, {b}");
        if kind != "add" {
            let can_coerce = !matches!(kind, "seq" | "sne")
                && !(self.string_bounds.contains_key(a) && self.string_bounds.contains_key(b));
            let numeric = matches!(
                kind,
                "sub"
                    | "mul"
                    | "div"
                    | "mod"
                    | "exp"
                    | "bitand"
                    | "bitor"
                    | "bitxor"
                    | "shl"
                    | "sar"
                    | "shr"
            );
            let result = if numeric && can_coerce {
                let result = self.op(op);
                self.flow.seed(self.value_flow(&result), Fact::Primitive);
                self.propagate_bigint(a, &result);
                self.propagate_bigint(b, &result);
                result
            } else {
                self.bounded(op, 40)
            };
            if can_coerce {
                self.check_coercion_exception(&result, &[a, b]);
            }
            return result;
        }
        const MAX_STRING_LENGTH: u32 = (1 << 29) - 24; // V8 on 64-bit targets
        if let Some(sum) = self
            .string_bounds
            .get(a)
            .zip(self.string_bounds.get(b))
            .and_then(|(&a, &b)| a.checked_add(b))
            && sum <= MAX_STRING_LENGTH
        {
            return self.bounded(op, sum.max(40));
        }
        let result = self.op(op);
        self.check_builtin_exception(&result);
        self.flow.seed(self.value_flow(&result), Fact::Primitive);
        self.propagate_bigint(a, &result);
        self.propagate_bigint(b, &result);
        result
    }
    pub(super) fn unary(&mut self, kind: &str, a: &str) -> String {
        let op = format!("dyn.unary {kind} {a}");
        if kind == "tostring" {
            if let Some(&bound) = self.string_bounds.get(a) {
                return self.bounded(op, bound);
            }
            let result = self.op(op);
            self.flow.seed(self.value_flow(&result), Fact::Primitive);
            self.check_coercion_exception(&result, &[a]);
            return result;
        }
        let known_bounded = self.string_bounds.contains_key(a);
        let keeps_bigint = matches!(kind, "neg" | "tonumeric" | "bitnot" | "inc" | "dec");
        let result = if keeps_bigint && !known_bounded {
            let result = self.op(op);
            self.flow.seed(self.value_flow(&result), Fact::Primitive);
            self.propagate_bigint(a, &result);
            result
        } else {
            self.bounded(op, 40)
        };
        if !known_bounded && (keeps_bigint || kind == "plus") {
            self.check_coercion_exception(&result, &[a]);
        }
        result
    }
    pub(super) fn truthy(&mut self, a: &str) -> String {
        self.op(format!("dyn.truthy {a}"))
    }

    pub(super) fn short_circuit(
        &mut self,
        op: LogicalOperator,
        lhs: &str,
        rhs: impl FnOnce(&mut Self) -> Result<String>,
    ) -> Result<String> {
        let rhs_b = self.block();
        let join = self.block();
        match op {
            LogicalOperator::And => {
                let c = self.truthy(lhs);
                self.term(format!(
                    "cf.cond_br {c}, {rhs_b}, {join}({lhs} : !dyn.value)"
                ));
            }
            LogicalOperator::Or => {
                let c = self.truthy(lhs);
                self.term(format!(
                    "cf.cond_br {c}, {join}({lhs} : !dyn.value), {rhs_b}"
                ));
            }
            LogicalOperator::Coalesce => {
                let c = self.op(format!("dyn.is_nullish {lhs}"));
                self.term(format!(
                    "cf.cond_br {c}, {rhs_b}, {join}({lhs} : !dyn.value)"
                ));
            }
        }
        self.start(&rhs_b);
        let r = rhs(self)?;
        self.term(format!("cf.br {join}({r} : !dyn.value)"));
        let result = self.start_with_arg(&join);
        self.flow
            .connect(self.value_flow(lhs), self.value_flow(&result));
        self.flow
            .connect(self.value_flow(&r), self.value_flow(&result));
        Ok(result)
    }

    pub(super) fn unary_expr(&mut self, u: &UnaryExpression<'_>) -> Result<String> {
        if u.operator == UnaryOperator::Delete {
            return self.delete(&u.argument);
        }
        if u.operator == UnaryOperator::Typeof
            && let Expression::Identifier(id) = unwrap(&u.argument)
        {
            let plan = self.prepare_eval_reference(id);
            return plan.dispatch(
                self,
                |g, _, value| Ok(g.unary("typeof", value)),
                |g, fallback| {
                    let value = match fallback {
                        Fallback::Realm => g.read_eval_global(id.name.as_str(), true),
                        Fallback::Binding(symbol) => g.read_named_binding(symbol, id),
                        Fallback::Original => return g.typeof_ident(id),
                    };
                    Ok(g.unary("typeof", &value))
                },
            );
        }
        let v = self.expr(&u.argument)?;
        Ok(match u.operator {
            UnaryOperator::UnaryPlus => self.unary("plus", &v),
            UnaryOperator::UnaryNegation => self.unary("neg", &v),
            UnaryOperator::LogicalNot => self.unary("not", &v),
            UnaryOperator::BitwiseNot => self.unary("bitnot", &v),
            UnaryOperator::Typeof => self.unary("typeof", &v),
            UnaryOperator::Void => self.undefined(),
            UnaryOperator::Delete => return unsupported(u.span, "`delete`"),
        })
    }

    fn typeof_ident(&mut self, id: &IdentifierReference<'_>) -> Result<String> {
        if let Some(value) = self.intl_namespace_typeof(id)? {
            return Ok(value);
        }
        if self.symbol(id).is_none()
            && self.m.is_commonjs()
            && graph::commonjs::PARAMS.contains(&id.name.as_str())
        {
            let value = self.wrapper_get(id.name.as_str());
            return Ok(self.unary("typeof", &value));
        }
        if let Some(global) = self.script_global(id).cloned() {
            let value = self.read_script_global(&global, id.name.as_str());
            return Ok(self.unary("typeof", &value));
        }
        match self.symbol(id) {
            Some(sym) if self.direct_declaration(sym).is_some() => {
                return Ok(self.string(b"function"));
            }
            Some(sym) if let Some(name) = self.eval_global_name(sym) => {
                let value = self.read_eval_global(&name, true);
                return Ok(self.unary("typeof", &value));
            }
            None if id.name == "arguments" && self.has_arguments_binding() => {}
            None if self.m.host_script() => {
                let value = self.read_eval_global(id.name.as_str(), true);
                return Ok(self.unary("typeof", &value));
            }
            None if id.name.as_str() == "Array" && !self.observes_realm => {
                return Ok(self.string(b"function"));
            }
            None if self.has_realm_binding(id.name.as_str()) => {
                let value = self.realm_get(id.name.as_str(), true);
                return Ok(self.unary("typeof", &value));
            }
            None if is_host_global(id.name.as_str()) => {
                if let Some(kind) = self.static_node_global_type(id.name.as_str()) {
                    return Ok(self.string(kind));
                }
                return unsupported(id.span, &format!("the global `{}`", id.name.as_str()));
            }
            None if self.reads_realm_globals() => {
                let value = self.read_eval_global(id.name.as_str(), true);
                return Ok(self.unary("typeof", &value));
            }
            None if !matches!(id.name.as_str(), "undefined" | "NaN" | "Infinity") => {
                return Ok(self.string(b"undefined"));
            }
            _ => {}
        }
        let value = self.read_ident_base(id)?;
        let value = self.hint_value(value, id.span);
        Ok(self.unary("typeof", &value))
    }

    pub(super) fn assign(&mut self, a: &AssignmentExpression<'_>) -> Result<String> {
        if let Some(member) = a.left.as_member_expression() {
            return self.assign_property(member, a.operator, &a.right);
        }
        let AssignmentTarget::AssignmentTargetIdentifier(id) = &a.left else {
            let value = self.expr(&a.right)?;
            self.assign_target(&a.left, &value, PatternOrigin::Expression(&a.right))?;
            return Ok(value);
        };
        let kind = match a.operator {
            AssignmentOperator::Assign => {
                return self.write_ident_with(id, |g| g.named_expr(&a.right, id.name.as_str()));
            }
            AssignmentOperator::LogicalAnd => Some(LogicalOperator::And),
            AssignmentOperator::LogicalOr => Some(LogicalOperator::Or),
            AssignmentOperator::LogicalNullish => Some(LogicalOperator::Coalesce),
            _ => None,
        };
        if let Some(op) = kind {
            let cur = self.read_ident(id)?;
            return self.short_circuit(op, &cur, |g| {
                let v = g.named_expr(&a.right, id.name.as_str())?;
                g.write_ident(id, &v)?;
                Ok(v)
            });
        }
        let kind = match a.operator {
            AssignmentOperator::Addition => "add",
            AssignmentOperator::Subtraction => "sub",
            AssignmentOperator::Multiplication => "mul",
            AssignmentOperator::Division => "div",
            AssignmentOperator::Remainder => "mod",
            AssignmentOperator::Exponential => "exp",
            AssignmentOperator::ShiftLeft => "shl",
            AssignmentOperator::ShiftRight => "sar",
            AssignmentOperator::ShiftRightZeroFill => "shr",
            AssignmentOperator::BitwiseOR => "bitor",
            AssignmentOperator::BitwiseXOR => "bitxor",
            AssignmentOperator::BitwiseAnd => "bitand",
            _ => unreachable!(),
        };
        let cur = self.read_ident(id)?;
        let rhs = self.expr(&a.right)?;
        let v = self.binary(kind, &cur, &rhs);
        self.write_ident(id, &v)?;
        Ok(v)
    }
}
