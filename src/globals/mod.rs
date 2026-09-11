//! Native globals (`console`, ...): pluggable host bindings.
//!
//! Each global lives in its own file and implements [`Global`]. To add
//! one (e.g. `process`, `Math`):
//!
//! 1. Create `src/globals/<name>.rs` with `pub(crate) struct <Name>;`
//!    implementing [`Global`].
//! 2. Add `mod <name>;` below and one entry in [`REGISTRY`].
//! 3. Add an `examples/<name>.ts` + an assertion in `tests/`.
//!
//! The lowering context is `&mut Gen` (see `crate::codegen`): globals
//! reuse its expression compiler and emit helpers, so bindings stay
//! small and never touch LLVM setup directly.

use anyhow::Result;
use oxc_ast::ast::CallExpression;

use crate::codegen::{Gen, Val};

mod console;
mod math;
mod number;
mod process;
pub(crate) mod timers;

/// A natively-implemented global object (e.g. `console`).
pub(crate) trait Global: Sync {
    /// JS-visible object name, e.g. `"console"`.
    fn object(&self) -> &'static str;
    /// Whether `object.method` is implemented here.
    fn supports(&self, method: &str) -> bool;
    /// Human-readable method list for diagnostics.
    fn supported_list(&self) -> &'static str;
    /// Lower `object.method(...)` to a value.
    fn lower<'ctx>(
        &self,
        gen: &mut Gen<'ctx>,
        method: &str,
        call: &CallExpression<'_>,
    ) -> Result<Val<'ctx>>;
    /// Lower `object.prop` constants (default: none).
    fn member<'ctx>(&self, gen: &mut Gen<'ctx>, property: &str) -> Result<Option<Val<'ctx>>> {
        let _ = (gen, property);
        Ok(None)
    }
}

/// All linked-in globals. Order matters only for diagnostics.
static REGISTRY: &[&dyn Global] = &[&console::Console, &math::Math, &number::Number, &process::Process];

/// Whether `name` is a known native global object.
pub(crate) fn is_global(name: &str) -> bool {
    REGISTRY.iter().any(|g| g.object() == name)
}

/// Try lowering `object.method(...)` via the registry.
///
/// Returns `Ok(None)` when `object` is not a known global (caller falls
/// back to user-function calls); errors when the object is known but the
/// method/args are unsupported.
pub(crate) fn lower_global<'ctx>(
    gen: &mut Gen<'ctx>,
    object: &str,
    method: &str,
    call: &CallExpression<'_>,
) -> Result<Option<Val<'ctx>>> {
    for g in REGISTRY {
        if g.object() == object {
            if g.supports(method) {
                return Ok(Some(g.lower(gen, method, call)?));
            }
            anyhow::bail!(
                "unsupported `{object}.{method}` (supported: {})",
                g.supported_list(),
            );
        }
    }
    Ok(None)
}

/// Try lowering `object.prop` constants via the registry.
///
/// Returns `Ok(None)` when no global provides the member.
pub(crate) fn lower_member<'ctx>(
    gen: &mut Gen<'ctx>,
    object: &str,
    property: &str,
) -> Result<Option<Val<'ctx>>> {
    for g in REGISTRY {
        if g.object() == object {
            return g.member(gen, property);
        }
    }
    Ok(None)
}
