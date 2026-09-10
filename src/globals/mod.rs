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
use inkwell::values::FloatValue;
use oxc_ast::ast::CallExpression;

use crate::codegen::Gen;

mod console;

/// A natively-implemented global object (e.g. `console`).
pub(crate) trait Global: Sync {
    /// JS-visible object name, e.g. `"console"`.
    fn object(&self) -> &'static str;
    /// Whether `object.method` is implemented here.
    fn supports(&self, method: &str) -> bool;
    /// Human-readable method list for diagnostics.
    fn supported_list(&self) -> &'static str;
    /// Lower `object.method(...)` to a numeric value.
    fn lower<'ctx>(
        &self,
        gen: &mut Gen<'ctx>,
        method: &str,
        call: &CallExpression<'_>,
    ) -> Result<FloatValue<'ctx>>;
}

/// All linked-in globals. Order matters only for diagnostics.
static REGISTRY: &[&dyn Global] = &[&console::Console];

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
) -> Result<Option<FloatValue<'ctx>>> {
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
