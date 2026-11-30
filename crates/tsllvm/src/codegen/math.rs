use std::sync::OnceLock;

use crate::modules::builtins::REGISTRY;

use super::*;

pub(super) fn numeric_global(name: &str) -> bool {
    name == "Math"
        || REGISTRY
            .lines()
            .filter_map(|line| line.strip_prefix("NUMBER_GLOBAL(")?.split_once(", "))
            .any(|(binding, _)| binding == name)
}

#[derive(Clone, Copy)]
pub(super) struct MathMethod<'a> {
    pub(super) name: &'a str,
    pub(super) id: usize,
    arity: Option<usize>,
}

impl MathMethod<'_> {
    pub(super) fn consumed(self, count: usize) -> usize {
        self.arity.map_or(count, |arity| arity.min(count))
    }
}

fn math_methods() -> &'static HashMap<&'static str, MathMethod<'static>> {
    static METHODS: OnceLock<HashMap<&str, MathMethod<'_>>> = OnceLock::new();
    METHODS.get_or_init(|| {
        let base = REGISTRY
            .lines()
            .filter(|line| line.starts_with("CONSOLE(") || line.starts_with("CONSTRUCTOR("))
            .count();
        REGISTRY
            .lines()
            .filter_map(|line| line.strip_prefix("MATH_METHOD(")?.strip_suffix(')'))
            .enumerate()
            .map(|(index, entry)| {
                let mut fields = entry.split(", ");
                let name = fields.next().expect("Math method name");
                let length = fields.next().expect("Math method length");
                let policy = fields.next().expect("Math argument policy");
                let arity = (policy != "Variadic").then(|| length.parse().expect("Math arity"));
                (
                    name,
                    MathMethod {
                        name,
                        id: base + index,
                        arity,
                    },
                )
            })
            .collect()
    })
}

pub(super) fn math_method(
    call: &CallExpression<'_>,
    scoping: &Scoping,
) -> Option<MathMethod<'static>> {
    let Expression::StaticMemberExpression(member) = unwrap(&call.callee) else {
        return None;
    };
    let Expression::Identifier(owner) = unwrap(&member.object) else {
        return None;
    };
    if owner.name != "Math"
        || member.optional
        || call.optional
        || owner
            .reference_id
            .get()
            .and_then(|id| scoping.get_reference(id).symbol_id())
            .is_some()
    {
        return None;
    }
    math_methods().get(member.property.name.as_str()).copied()
}
