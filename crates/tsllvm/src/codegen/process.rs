//! Publish the disk entry identity to the native Node process object.

use std::fmt::Write as _;
use std::path::Path;

use super::mlir_str;

pub(super) fn emit_entry(out: &mut String, entry: &Path) {
    let filename = entry.to_string_lossy();
    let _ = writeln!(
        out,
        "    %process_entry_file = dyn.string {}\n    dyn.process.entry %process_entry_file",
        mlir_str(filename.as_bytes())
    );
}
