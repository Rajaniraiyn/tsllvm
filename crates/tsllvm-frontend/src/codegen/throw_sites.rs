//! Source excerpts for explicit throws that reach the Node host boundary.

use super::*;
use crate::diagnostics::SourceLine;

pub(super) fn excerpt(path: &str, source: SourceLine<'_>) -> String {
    let line = source.number;
    let text = source.text;
    if text.contains("node-do-not-add-exception-line") {
        return String::new();
    }
    let mut excerpt = format!("\n{path}:{line}\n{text}\n");
    // Node takes V8's UTF-16 column but scans the encoded bytes for
    // tabs, then caps the underline at 1020 bytes.
    let caret = source.prefix().encode_utf16().count();
    for &byte in text.as_bytes().iter().take(caret.min(1020)) {
        if byte == 0 {
            break;
        }
        excerpt.push(if byte == b'\t' { '\t' } else { ' ' });
    }
    if caret < 1020 && text.as_bytes().get(caret).is_some_and(|&b| b != 0) {
        excerpt.push('^');
    }
    excerpt.push('\n');
    excerpt
}

impl FnGen<'_, '_, '_> {
    pub(super) fn throw_statement(&mut self, stmt: &ThrowStatement<'_>) -> Result<()> {
        let value = self.expr(&stmt.argument)?;
        if let Some(path) = &self.m.throw_display_path
            && let Some(source) = self.m.locations.source_line(self.m.source, stmt.span)
        {
            let excerpt = excerpt(path, source);
            self.propagate_throw(self.value_flow(&value), |g| {
                g.line(format!(
                    "{dyn_op_raise_at} {value}, {}",
                    mlir_str(excerpt.as_bytes()),
                    dyn_op_raise_at = crate::dyn_ops::DynOp::RaiseAt
                ));
            });
        } else {
            self.complete(Completion::Throw, Some(&value));
        }
        Ok(())
    }
}
