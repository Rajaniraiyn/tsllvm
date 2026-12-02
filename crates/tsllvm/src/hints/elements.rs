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
        // Zero denotes a dense JS Number array.
        let (kind, bigint) = crate::intrinsic_registry::typed_array_kind(name)?;
        Some(Self {
            kind,
            value: if bigint { Hint::Bigint } else { Hint::Number },
        })
    }
}
