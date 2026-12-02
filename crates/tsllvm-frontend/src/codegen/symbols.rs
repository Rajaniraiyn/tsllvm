//! MLIR global names for module-graph storage.

use oxc_syntax::symbol::SymbolId;

use crate::modules::{ModuleId, Slot};

pub(crate) fn global_name(id: ModuleId, sym: SymbolId) -> String {
    format!("mod{id}.binding{}", sym.index())
}

pub(crate) fn default_name(id: ModuleId) -> String {
    format!("mod{id}.default")
}

pub(crate) fn commonjs_named(id: ModuleId, index: usize) -> String {
    format!("mod{id}.export{index}")
}

impl Slot {
    pub(crate) fn symbol(self) -> String {
        match self {
            Self::Binding(id, sym) => global_name(id, sym),
            Self::Default(id) => default_name(id),
            Self::CommonJsExport(id, index) => commonjs_named(id, index),
        }
    }
}
