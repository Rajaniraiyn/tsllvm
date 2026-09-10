//! Optional GC hooks.
//!
//! The V0 numeric core allocates nothing on the heap, so GC is absent
//! by default (zero-cost: this module compiles to nothing without the
//! `gc` feature, like Perry linking only used runtime features).
//!
//! Design (borrowed from Perry/ts-aot, adapted):
//! - Dynamic values later become 64-bit NaN-boxed words (doubles inline,
//!   heap pointers in NaN payloads — same trick as JavaScriptCore).
//! - Heap allocations emit *inline* LLVM IR (bump pointer) so the
//!   optimizer sees through them, instead of opaque runtime calls.
//! - Collection strategy ladder:
//!   1. `gc` off: bump/arena only, no collection (CLI-friendly).
//!   2. Conservative fallback (Boehm-style) — one Cargo dep, no
//!      codegen cooperation needed.
//!   3. Precise mark-sweep via LLVM shadow-stack roots (`llvm.gcroot`):
//!      simple, Go-like "stop-the-world but rarely stops" for V1.
//!   4. Statepoints (`llvm.experimental.gc.statepoint`) only if
//!      profiling ever justifies the complexity.
//!
//! This module currently exposes the root-registration API surface so
//! string/array lowering can be written against it before any collector
//! lands.

/// A GC root slot. Without `gc`, registering is a no-op.
#[derive(Debug, Clone, Copy)]
pub struct GcRoot {
    #[cfg(feature = "gc")]
    pub slot: *mut u64,
}

impl GcRoot {
    /// Register a stack slot holding a (possibly heap) value.
    #[must_use]
    pub fn register(_slot: *mut u64) -> Self {
        #[cfg(feature = "gc")]
        {
            // TODO: push onto the shadow-stack chain.
            Self { slot: _slot }
        }
        #[cfg(not(feature = "gc"))]
        {
            let _ = _slot;
            Self {}
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn root_registration_is_zero_cost_without_feature() {
        let mut word: u64 = 0;
        let _root = GcRoot::register(core::ptr::addr_of_mut!(word));
    }
}
