use super::*;

fn utf8_label(label: &str) -> bool {
    let label = label.trim_matches(['\t', '\n', '\x0c', '\r', ' ']);
    [
        "utf-8",
        "utf8",
        "unicode-1-1-utf-8",
        "unicode11utf8",
        "unicode20utf8",
        "x-unicode20utf8",
    ]
    .iter()
    .any(|alias| label.eq_ignore_ascii_case(alias))
}

impl FnGen<'_, '_, '_> {
    pub(super) fn record_text_decoder_label(&mut self, callee: &str, new: &NewExpression<'_>) {
        let Some(first) = new.arguments.first() else {
            return;
        };
        let supported = match first {
            Argument::SpreadElement(_) => false,
            argument => match unwrap(argument.to_expression()) {
                Expression::StringLiteral(label) => label.value.as_str().is_some_and(utf8_label),
                Expression::Identifier(id) => {
                    id.name == "undefined"
                        && self.symbol(id).is_none()
                        && self.script_global(id).is_none()
                }
                Expression::UnaryExpression(expr) => expr.operator == UnaryOperator::Void,
                _ => false,
            },
        };
        if !supported {
            self.flow
                .text_decoder_label(self.value_flow(callee), first.span());
        }
    }
}
