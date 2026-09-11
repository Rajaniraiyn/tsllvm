//! TypeScript and ECMAScript to LLVM IR and native code.
//!
//! The current direct OXC-to-LLVM backend is a restricted prototype retained
//! while the compiler moves toward resolved HIR and semantic IR.
//!
//! V0 numeric-only core: every runtime value is an `f64` (booleans are
//! `0.0` / `1.0`). Declared `: number` annotations and literal shapes are
//! tracked in [`types`] so later versions can split into `i32` / `f64` /
//! tagged-union paths without changing the frontend.

pub mod bundler;
pub mod codegen;
pub mod frontend;
pub mod gc;
pub mod globals;
pub mod optimizer;
pub mod types;

pub use codegen::Compiler;
pub use frontend::{parse_program, ParseError};
