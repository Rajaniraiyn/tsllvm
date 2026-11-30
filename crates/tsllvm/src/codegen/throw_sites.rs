//! Source excerpts for explicit throws that reach the CommonJS host boundary.

use std::cell::OnceCell;
use std::path::{Path, PathBuf};

use super::*;
use crate::diagnostics::LineIndex;

pub(super) struct ThrowSites {
    path: PathBuf,
    lines: OnceCell<LineIndex>,
}

impl ThrowSites {
    pub(super) fn new(path: &Path) -> Self {
        Self {
            path: path.into(),
            lines: OnceCell::new(),
        }
    }

    fn excerpt(&self, source: &str, span: Span) -> String {
        let offset = span.start as usize;
        let lines = self.lines.get_or_init(|| LineIndex::new(source));
        let (line, column) = lines.location(offset);
        let start = offset - (column - 1);
        let text = source[start..]
            .split(['\r', '\n', '\u{2028}', '\u{2029}'])
            .next()
            .unwrap_or_default();
        if text.contains("node-do-not-add-exception-line") {
            return String::new();
        }
        let mut excerpt = format!("\n{}:{line}\n{text}\n", self.path.display());
        // Node takes V8's UTF-16 column but scans the encoded bytes for
        // tabs, then caps the underline at 1020 bytes.
        let caret = source[start..offset].encode_utf16().count();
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
}

impl FnGen<'_, '_, '_> {
    pub(super) fn throw_statement(&mut self, stmt: &ThrowStatement<'_>) -> Result<()> {
        let value = self.expr(&stmt.argument)?;
        if let Some(sites) = &self.m.throw_sites {
            let excerpt = sites.excerpt(self.m.source, stmt.span);
            self.propagate_throw(self.value_flow(&value), |g| {
                g.line(format!(
                    "dyn.raise_at {value}, {}",
                    mlir_str(excerpt.as_bytes())
                ));
            });
        } else {
            self.complete(Completion::Throw, Some(&value));
        }
        Ok(())
    }
}
