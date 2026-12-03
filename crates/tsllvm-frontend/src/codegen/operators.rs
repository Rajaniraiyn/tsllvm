//! Operator lowering: binary, unary, logical and assignment expressions.

use super::*;

#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) enum BinOp {
    Equality,
    Inequality,
    StrictEquality,
    StrictInequality,
    LessThan,
    LessEqualThan,
    GreaterThan,
    GreaterEqualThan,
    Addition,
    Subtraction,
    Multiplication,
    Division,
    Remainder,
    Exponential,
    ShiftLeft,
    ShiftRight,
    ShiftRightZeroFill,
    BitwiseOr,
    BitwiseXor,
    BitwiseAnd,
    In,
    Instanceof,
}

impl BinOp {
    fn mlir_name(self) -> &'static str {
        match self {
            Self::Equality => "eq",
            Self::Inequality => "ne",
            Self::StrictEquality => "seq",
            Self::StrictInequality => "sne",
            Self::LessThan => "lt",
            Self::LessEqualThan => "le",
            Self::GreaterThan => "gt",
            Self::GreaterEqualThan => "ge",
            Self::Addition => "add",
            Self::Subtraction => "sub",
            Self::Multiplication => "mul",
            Self::Division => "div",
            Self::Remainder => "mod",
            Self::Exponential => "exp",
            Self::ShiftLeft => "shl",
            Self::ShiftRight => "sar",
            Self::ShiftRightZeroFill => "shr",
            Self::BitwiseOr => "bitor",
            Self::BitwiseXor => "bitxor",
            Self::BitwiseAnd => "bitand",
            Self::In | Self::Instanceof => unreachable!("object operators have dedicated Dyn ops"),
        }
    }
}

impl From<BinaryOperator> for BinOp {
    fn from(operator: BinaryOperator) -> Self {
        match operator {
            BinaryOperator::Equality => Self::Equality,
            BinaryOperator::Inequality => Self::Inequality,
            BinaryOperator::StrictEquality => Self::StrictEquality,
            BinaryOperator::StrictInequality => Self::StrictInequality,
            BinaryOperator::LessThan => Self::LessThan,
            BinaryOperator::LessEqualThan => Self::LessEqualThan,
            BinaryOperator::GreaterThan => Self::GreaterThan,
            BinaryOperator::GreaterEqualThan => Self::GreaterEqualThan,
            BinaryOperator::Addition => Self::Addition,
            BinaryOperator::Subtraction => Self::Subtraction,
            BinaryOperator::Multiplication => Self::Multiplication,
            BinaryOperator::Division => Self::Division,
            BinaryOperator::Remainder => Self::Remainder,
            BinaryOperator::Exponential => Self::Exponential,
            BinaryOperator::ShiftLeft => Self::ShiftLeft,
            BinaryOperator::ShiftRight => Self::ShiftRight,
            BinaryOperator::ShiftRightZeroFill => Self::ShiftRightZeroFill,
            BinaryOperator::BitwiseOR => Self::BitwiseOr,
            BinaryOperator::BitwiseXOR => Self::BitwiseXor,
            BinaryOperator::BitwiseAnd => Self::BitwiseAnd,
            BinaryOperator::In => Self::In,
            BinaryOperator::Instanceof => Self::Instanceof,
        }
    }
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) enum UnOp {
    Plus,
    Negate,
    LogicalNot,
    BitwiseNot,
    Typeof,
    ToString,
    ToNumeric,
    Increment,
    Decrement,
}

impl UnOp {
    fn mlir_name(self) -> &'static str {
        match self {
            Self::Plus => "plus",
            Self::Negate => "neg",
            Self::LogicalNot => "not",
            Self::BitwiseNot => "bitnot",
            Self::Typeof => "typeof",
            Self::ToString => "tostring",
            Self::ToNumeric => "tonumeric",
            Self::Increment => "inc",
            Self::Decrement => "dec",
        }
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn binary(&mut self, kind: BinOp, a: &str, b: &str) -> String {
        match kind {
            BinOp::In => {
                return self.checked_object_op(format!(
                    "{dyn_op_object_has} {a}, {b}",
                    dyn_op_object_has = crate::dyn_ops::DynOp::ObjectHas
                ));
            }
            BinOp::Instanceof => {
                return self.checked_object_op(format!(
                    "{dyn_op_instance_of} {a}, {b}",
                    dyn_op_instance_of = crate::dyn_ops::DynOp::InstanceOf
                ));
            }
            _ => {}
        }
        let op = format!(
            "{dyn_op_binary} {} {a}, {b}",
            kind.mlir_name(),
            dyn_op_binary = crate::dyn_ops::DynOp::Binary
        );
        if kind != BinOp::Addition {
            let can_coerce = !matches!(kind, BinOp::StrictEquality | BinOp::StrictInequality)
                && !(self.string_bounds.contains_key(a) && self.string_bounds.contains_key(b));
            let numeric = matches!(
                kind,
                BinOp::Subtraction
                    | BinOp::Multiplication
                    | BinOp::Division
                    | BinOp::Remainder
                    | BinOp::Exponential
                    | BinOp::BitwiseAnd
                    | BinOp::BitwiseOr
                    | BinOp::BitwiseXor
                    | BinOp::ShiftLeft
                    | BinOp::ShiftRight
                    | BinOp::ShiftRightZeroFill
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
    pub(super) fn unary(&mut self, kind: UnOp, a: &str) -> String {
        let op = format!(
            "{dyn_op_unary} {} {a}",
            kind.mlir_name(),
            dyn_op_unary = crate::dyn_ops::DynOp::Unary
        );
        if kind == UnOp::ToString {
            if let Some(&bound) = self.string_bounds.get(a) {
                return self.bounded(op, bound);
            }
            let result = self.op(op);
            self.flow.seed(self.value_flow(&result), Fact::Primitive);
            self.check_coercion_exception(&result, &[a]);
            return result;
        }
        let known_bounded = self.string_bounds.contains_key(a);
        let keeps_bigint = matches!(
            kind,
            UnOp::Negate | UnOp::ToNumeric | UnOp::BitwiseNot | UnOp::Increment | UnOp::Decrement
        );
        let result = if keeps_bigint && !known_bounded {
            let result = self.op(op);
            self.flow.seed(self.value_flow(&result), Fact::Primitive);
            self.propagate_bigint(a, &result);
            result
        } else {
            self.bounded(op, 40)
        };
        if !known_bounded && (keeps_bigint || kind == UnOp::Plus) {
            self.check_coercion_exception(&result, &[a]);
        }
        result
    }
    pub(super) fn truthy(&mut self, a: &str) -> String {
        self.op(format!(
            "{dyn_op_truthy} {a}",
            dyn_op_truthy = crate::dyn_ops::DynOp::Truthy
        ))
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
                let c = self.op(format!(
                    "{dyn_op_is_nullish} {lhs}",
                    dyn_op_is_nullish = crate::dyn_ops::DynOp::IsNullish
                ));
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
                |g, _, value| Ok(g.unary(UnOp::Typeof, value)),
                |g, fallback| {
                    let value = match fallback {
                        Fallback::Realm => g.read_eval_global(id.name.as_str(), true),
                        Fallback::Binding(symbol) => g.read_named_binding(symbol, id),
                        Fallback::Original => return g.typeof_ident(id),
                    };
                    Ok(g.unary(UnOp::Typeof, &value))
                },
            );
        }
        let v = self.expr(&u.argument)?;
        let kind = match u.operator {
            UnaryOperator::UnaryPlus => UnOp::Plus,
            UnaryOperator::UnaryNegation => UnOp::Negate,
            UnaryOperator::LogicalNot => UnOp::LogicalNot,
            UnaryOperator::BitwiseNot => UnOp::BitwiseNot,
            UnaryOperator::Typeof => UnOp::Typeof,
            UnaryOperator::Void => return Ok(self.undefined()),
            UnaryOperator::Delete => return unsupported(u.span, "`delete`"),
        };
        Ok(self.unary(kind, &v))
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
            return Ok(self.unary(UnOp::Typeof, &value));
        }
        if let Some(global) = self.script_global(id).cloned() {
            let value = self.read_script_global(&global, id.name.as_str());
            return Ok(self.unary(UnOp::Typeof, &value));
        }
        match self.symbol(id) {
            Some(sym) if self.direct_declaration(sym).is_some() => {
                return Ok(self.string(b"function"));
            }
            Some(sym) if let Some(name) = self.eval_global_name(sym) => {
                let value = self.read_eval_global(&name, true);
                return Ok(self.unary(UnOp::Typeof, &value));
            }
            None if id.name == "arguments" && self.has_arguments_binding() => {}
            None if self.m.host_script() => {
                let value = self.read_eval_global(id.name.as_str(), true);
                return Ok(self.unary(UnOp::Typeof, &value));
            }
            None if id.name.as_str() == "Array" && !self.observes_realm => {
                return Ok(self.string(b"function"));
            }
            None if self.has_realm_binding(id.name.as_str()) => {
                let value = self.realm_get(id.name.as_str(), true);
                return Ok(self.unary(UnOp::Typeof, &value));
            }
            None if is_host_global(id.name.as_str()) => {
                if let Some(kind) = self.static_node_global_type(id.name.as_str()) {
                    return Ok(self.string(kind));
                }
                return unsupported(id.span, &format!("the global `{}`", id.name.as_str()));
            }
            None if self.reads_realm_globals() => {
                let value = self.read_eval_global(id.name.as_str(), true);
                return Ok(self.unary(UnOp::Typeof, &value));
            }
            None if !matches!(id.name.as_str(), "undefined" | "NaN" | "Infinity") => {
                return Ok(self.string(b"undefined"));
            }
            _ => {}
        }
        let value = self.read_ident_base(id)?;
        let value = self.hint_value(value, id.span);
        Ok(self.unary(UnOp::Typeof, &value))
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
        let kind = BinOp::from(
            a.operator
                .to_binary_operator()
                .expect("compound assignment"),
        );
        let cur = self.read_ident(id)?;
        let rhs = self.expr(&a.right)?;
        let v = self.binary(kind, &cur, &rhs);
        self.write_ident(id, &v)?;
        Ok(v)
    }
}
