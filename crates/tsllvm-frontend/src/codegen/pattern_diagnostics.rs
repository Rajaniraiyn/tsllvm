use super::*;

#[derive(Clone, Copy)]
pub(super) enum PatternOrigin<'e, 'a> {
    Expression(&'e Expression<'a>),
    Parameter { has_default: bool },
    Catch,
    Iteration,
    Nested,
}

impl PatternOrigin<'_, '_> {
    pub(super) fn iterator_message(self) -> String {
        match self {
            Self::Expression(expr) => match unwrap(expr) {
                Expression::Identifier(_)
                | Expression::NumericLiteral(_)
                | Expression::BooleanLiteral(_) => iterator_expression_message(expr),
                Expression::CallExpression(call) => mlir_str(
                    format!(
                        "{} is not a function or its return value is not iterable",
                        expression_label(&call.callee)
                    )
                    .as_bytes(),
                ),
                _ => mlir_str(b":"),
            },
            Self::Iteration => mlir_str(b".for is not iterable"),
            _ => mlir_str(b":"),
        }
    }

    fn label(self, primitive: &str) -> String {
        match self {
            Self::Expression(expr) => expression_label(expr),
            Self::Catch => ".catch".into(),
            Self::Iteration => ".for".into(),
            Self::Parameter { has_default: true } => "(intermediate value)".repeat(3),
            Self::Parameter { has_default: false } if primitive == "null" => "object null".into(),
            _ => primitive.into(),
        }
    }
}

pub(super) fn iterator_expression_message(expr: &Expression<'_>) -> String {
    let message = match unwrap(expr) {
        Expression::CallExpression(call) => format!(
            "{} is not a function or its return value is not iterable",
            expression_label(&call.callee)
        ),
        expression => format!("{} is not iterable", expression_label(expression)),
    };
    mlir_str(message.as_bytes())
}

pub(super) fn expression_label(expr: &Expression<'_>) -> String {
    match unwrap(expr) {
        Expression::Identifier(id) => id.name.as_str().into(),
        Expression::NullLiteral(_) => "null".into(),
        Expression::BooleanLiteral(boolean) => boolean.value.to_string(),
        Expression::ThisExpression(_) => "this".into(),
        Expression::StaticMemberExpression(member) => {
            format!(
                "{}.{}",
                expression_label(&member.object),
                member.property.name
            )
        }
        Expression::CallExpression(call) => format!("{}(...)", expression_label(&call.callee)),
        Expression::ObjectExpression(obj) => {
            format!(
                "{{{}}}",
                "(intermediate value)".repeat(obj.properties.len())
            )
        }
        Expression::NumericLiteral(n) => n.value.to_string(),
        Expression::UnaryExpression(u) if u.operator == UnaryOperator::Void => {
            format!("(void {})", expression_label(&u.argument))
        }
        Expression::ConditionalExpression(_) => {
            "(intermediate value)(intermediate value)(intermediate value)".into()
        }
        _ => "(intermediate value)".into(),
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn require_object_coercible(
        &mut self,
        value: &str,
        origin: PatternOrigin<'_, '_>,
        key: Option<&str>,
        property_load: bool,
    ) {
        let nullish = self.op(format!(
            "{dyn_op_is_nullish} {value}",
            dyn_op_is_nullish = crate::dyn_ops::DynOp::IsNullish
        ));
        let failure = self.block();
        let success = self.block();
        self.term(format!("cf.cond_br {nullish}, {failure}, {success}"));
        self.start(&failure);
        let undefined = self.undefined();
        let equal = self.binary(BinOp::StrictEquality, value, &undefined);
        let missing = self.truthy(&equal);
        let undefined_block = self.block();
        let null_block = self.block();
        self.term(format!(
            "cf.cond_br {missing}, {undefined_block}, {null_block}"
        ));
        for (block, primitive) in [(&undefined_block, "undefined"), (&null_block, "null")] {
            self.start(block);
            let label = origin.label(primitive);
            let message = match (property_load, key) {
                (true, Some(key)) => {
                    format!("Cannot read properties of {primitive} (reading '{key}')")
                }
                (true, None) => format!("Cannot read properties of {primitive}"),
                (false, Some(key)) => {
                    format!(
                        "Cannot destructure property '{key}' of '{label}' as it is {primitive}."
                    )
                }
                (false, None) => format!("Cannot destructure '{label}' as it is {primitive}."),
            };
            self.throw_error("TypeError", &message);
        }
        self.start(&success);
    }
}
