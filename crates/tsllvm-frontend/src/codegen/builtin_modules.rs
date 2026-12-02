//! Connect live Node exports to the link view's possible runtime values.

use super::*;
use crate::intrinsic_registry::{Builtin, console_method};

pub(super) fn connect_export(flow: &mut ErrorFlow, builtin: &Builtin, slot: usize, value: Flow) {
    if slot == 0 {
        return;
    }
    let name = builtin.exports[slot - 1];
    // Sync can copy a user-supplied property as well as the original intrinsic.
    flow.connect(Flow::Property(name.as_bytes().to_vec()), value.clone());
    if builtin.name == "node:console"
        && let Some(intrinsic) = console_method(name)
    {
        flow.seed(value, Fact::Intrinsic(intrinsic));
    }
}
