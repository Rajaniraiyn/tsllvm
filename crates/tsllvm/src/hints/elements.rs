use oxc_ast::ast::*;

use super::{Hint, annotations::classify};

#[derive(Clone, Copy)]
pub(crate) struct ElementHint {
    pub(crate) kind: u32,
    pub(crate) value: Hint,
}

impl ElementHint {
    pub(super) const NUMBERS: Self = Self {
        kind: 0,
        value: Hint::Number,
    };

    pub(super) fn for_type(ty: &TSType<'_>) -> Option<Self> {
        match ty {
            TSType::TSArrayType(array) if classify(&array.element_type) == Some(Hint::Number) => {
                Some(Self::NUMBERS)
            }
            TSType::TSTypeOperatorType(op) if op.operator == TSTypeOperatorOperator::Readonly => {
                Self::for_type(&op.type_annotation)
            }
            TSType::TSParenthesizedType(ty) => Self::for_type(&ty.type_annotation),
            TSType::TSTypeReference(reference) => {
                let TSTypeName::IdentifierReference(id) = &reference.type_name else {
                    return None;
                };
                match id.name.as_str() {
                    "Array" | "ReadonlyArray" => {
                        let [element] = reference.type_arguments.as_ref()?.params.as_slice() else {
                            return None;
                        };
                        (classify(element) == Some(Hint::Number)).then_some(Self::NUMBERS)
                    }
                    name => Self::typed_array(name),
                }
            }
            _ => None,
        }
    }

    fn typed_array(name: &str) -> Option<Self> {
        // Zero denotes a dense JS Number array. Typed array kinds follow the
        // runtime's BIN_* enumeration starting at one.
        include_str!("../../../../runtime/tsllvm_typed_array_intrinsics.def")
            .lines()
            .filter_map(|line| line.strip_prefix("TYPED_ARRAY_INTRINSIC("))
            .enumerate()
            .find_map(|(index, entry)| {
                let (constructor, rest) = entry.split_once(", ")?;
                let (kind, _) = rest.split_once(", ")?;
                (constructor == name).then(|| Self {
                    kind: index as u32 + 1,
                    value: if kind.starts_with("BIN_BIG") {
                        Hint::Bigint
                    } else {
                        Hint::Number
                    },
                })
            })
    }
}
