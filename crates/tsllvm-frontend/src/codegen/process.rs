//! Publish the disk entry identity to the native Node process object.

use std::fmt::Write as _;
use std::path::Path;

use super::mlir_str;

pub(super) fn emit_entry(out: &mut String, entry: &Path) {
    let filename = entry.to_string_lossy();
    let _ = writeln!(
        out,
        "    %process_entry_file = {dyn_op_string} {}\n    {dyn_op_process_entry} %process_entry_file",
        mlir_str(filename.as_bytes()),
        dyn_op_string = crate::dyn_ops::DynOp::String,
        dyn_op_process_entry = crate::dyn_ops::DynOp::ProcessEntry
    );
}
