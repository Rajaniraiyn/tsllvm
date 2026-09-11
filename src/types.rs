//! Optional-type layer.
//!
//! Design goal (the "rethink" vs perry-ts / scriptc):
//! types are *optional hints*, never required. When present — via an
//! explicit `: number` / `: boolean` annotation or via inference from
//! literals — codegen takes a *typed fast path* (LLVM `double`, and in
//! the future `i32` for provable ints). When absent, V0 still emits the
//! same `f64` code but records `Unknown`, reserving room for a future
//! tagged-union `JsValue` fallback without changing call sites.
//!
//! This module is intentionally pure (no LLVM dependency) so inference
//! rules are unit-testable.

use oxc_ast::ast::TSType;

/// Minimal language type lattice for V0.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum LangType {
    /// `number` — lowered to LLVM `double` in V0.
    Number,
    /// `boolean` — lowered to `0.0` / `1.0` doubles in V0 (native `i1`
    /// only at branch points). Future: real `i1` storage.
    Boolean,
    /// `void` — function return only; codegen emits `0.0` placeholder.
    Void,
    /// No annotation and nothing inferred yet. V0 emits `f64` anyway;
    /// future versions emit tagged `JsValue`.
    Unknown,
    /// `number[]` — heap array of doubles behind a struct pointer
    /// `{ len: i64, data: ptr }`. Arena-allocated (no GC), every access
    /// bounds-checked with a trap on violation.
    NumberArray,
    /// `string` — heap `{ len, data }`, arena-allocated.
    Str,
    /// Seen but not yet supported (object, ...). Kept so we can
    /// emit a clean diagnostic instead of silently miscompiling.
    Unsupported(&'static str),
}

impl LangType {
    #[must_use]
    pub const fn is_known_numeric(self) -> bool {
        matches!(self, Self::Number | Self::Boolean)
    }

    #[must_use]
    pub const fn llvm_mnemonic(self) -> &'static str {
        match self {
            Self::Number => "double (f64 fast path)",
            Self::Boolean => "double 0.0/1.0 (bool fast path)",
            Self::Void => "void → 0.0 placeholder",
            Self::Unknown => "generic f64 (future: tagged JsValue)",
            Self::Str => "string (arena heap { len, data })",
            Self::NumberArray => "number[] (arena heap array, bounds-checked)",
            Self::Unsupported(_) => "unsupported (diagnostic)",
        }
    }
}

/// Type-information provider backend.
///
/// OXC alone drives V0 (annotations + literal inference). A future
/// `--types=tsgo` backend (via `tsgo_client` IPC to a `tsgo` binary)
/// can plug in here for full-program inference without touching
/// codegen: codegen only ever sees [`LangType`] + [`NumericHint`].
pub trait TypeProvider {
    /// Declared type of a binding, if the provider knows it.
    fn declared_type(&self, binding: &str) -> Option<LangType>;
    /// Backend name for diagnostics (`--explain-types`).
    fn name(&self) -> &'static str;
}

/// OXC-only provider: explicit annotations; everything else `Unknown`
/// (literal shapes refine via [`infer_numeric_literal`] at each site).
#[derive(Debug, Default, Clone, Copy)]
pub struct OxcProvider;

impl TypeProvider for OxcProvider {
    fn declared_type(&self, _binding: &str) -> Option<LangType> {
        None
    }

    fn name(&self) -> &'static str {
        "oxc"
    }
}

/// Map an explicit TS annotation to [`LangType`].
#[must_use]
pub fn from_ts_annotation(ty: &TSType<'_>) -> LangType {
    match ty {
        TSType::TSNumberKeyword(_) => LangType::Number,
        TSType::TSBooleanKeyword(_) => LangType::Boolean,
        TSType::TSVoidKeyword(_) => LangType::Void,
        TSType::TSArrayType(arr) => match &arr.element_type {
            TSType::TSNumberKeyword(_) => LangType::NumberArray,
            _ => LangType::Unsupported("non-number array"),
        },
        TSType::TSStringKeyword(_) => LangType::Str,
        TSType::TSObjectKeyword(_)
        | TSType::TSTypeLiteral(_)
        | TSType::TSTypeReference(_) => LangType::Unsupported("object"),
        _ => LangType::Unknown,
    }
}

/// Infer a type from a numeric literal: integers that fit in `i32` are
/// flagged for the future int fast path (V0 still uses `f64`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum NumericHint {
    Int32,
    Float64,
}

#[must_use]
pub fn infer_numeric_literal(value: f64) -> NumericHint {
    if value.fract() == 0.0 && value >= f64::from(i32::MIN) && value <= f64::from(i32::MAX) {
        NumericHint::Int32
    } else {
        NumericHint::Float64
    }
}

/// One optimization note per binding — surfaced with `--explain-types`.
#[derive(Debug, Clone)]
pub struct TypeNote {
    pub binding: String,
    pub declared: LangType,
    pub hint: Option<NumericHint>,
    pub decision: String,
}

impl TypeNote {
    #[must_use]
    pub fn new(binding: &str, declared: LangType, hint: Option<NumericHint>) -> Self {
        let decision = match (declared, hint) {
            (LangType::Number, Some(NumericHint::Int32)) => {
                "declared :number + int literal → f64 now, i32 later".to_string()
            }
            (LangType::Number, _) => "declared :number → double fast path".to_string(),
            (LangType::Boolean, _) => "declared :boolean → 0.0/1.0 fast path".to_string(),
            (LangType::Unknown, Some(NumericHint::Int32)) => {
                "inferred int literal → f64 now, i32 later".to_string()
            }
            (LangType::Unknown, Some(NumericHint::Float64)) => {
                "inferred float literal → f64 fast path".to_string()
            }
            (LangType::Unknown, None) => "no annotation → generic f64".to_string(),
            (LangType::Str, _) => "declared :string → heap string".to_string(),
            (LangType::NumberArray, _) => {
                "number[] → arena heap array, bounds-checked".to_string()
            }
            (LangType::Void, _) => "void return".to_string(),
            (LangType::Unsupported(what), _) => format!("unsupported type ({what})"),
        };
        Self {
            binding: binding.to_string(),
            declared,
            hint,
            decision,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn int_hint_for_integers() {
        assert_eq!(infer_numeric_literal(42.0), NumericHint::Int32);
        assert_eq!(infer_numeric_literal(4.5), NumericHint::Float64);
    }
}
