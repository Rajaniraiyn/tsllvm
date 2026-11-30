//! Binding access contracts used when emitting reads and assignments.

use super::*;

impl FnGen<'_, '_, '_> {
    // The frontend validates which exception payloads can reach a catch
    // before backend SSA facts are available. Preserve its diagnostic model
    // while emitting the actual TDZ checks independently.
    pub(super) fn tdz_exception_is_observable(&self, sym: SymbolId, use_start: u32) -> bool {
        if self.m.closures.control_flow_tdz.contains(&sym) {
            return true;
        }
        match self.m.bindings[&sym] {
            Binding::Local {
                owner, decl_end, ..
            } if owner == self.idx => use_start < decl_end,
            Binding::Global { decl_end, .. } => self.idx != 0 || use_start < decl_end,
            _ => true,
        }
    }

    pub(super) fn binding_may_have_tdz(&self, sym: SymbolId) -> bool {
        match self.m.bindings[&sym] {
            Binding::Local { owner, lexical, .. } => {
                // A by-value capture is a snapshot taken after initialization.
                lexical && (owner == self.idx || self.m.closures.cells.contains(&sym))
            }
            Binding::Global { lexical, .. } => lexical,
            Binding::ClassName { .. } => true,
            Binding::SelfName { .. } => false,
        }
    }
}
