//! Share RegExp parsing and control-flow construction between AOT and JIT.
mod compile;
mod first;
pub mod ir;
mod matcher;
#[cfg(feature = "native")]
mod native;
mod sets;

pub use compile::{CompiledMatcher, ConstructorError, compile_constructor, compile_pattern, wtf8};
pub use first::StartUnits;

use oxc_ast::ast::RegExpFlags;
use oxc_span::Span;
use std::{collections::HashMap, fmt::Write};

#[derive(Debug)]
pub struct PatternError {
    pub span: Span,
    pub message: String,
}

type Result<T> = std::result::Result<T, PatternError>;

fn unsupported<T>(span: Span, what: &str) -> Result<T> {
    Err(PatternError {
        span,
        message: format!("not supported yet: {what}"),
    })
}
