//! Source locations for textual MLIR emission.

use std::fmt::{self, Write as _};
use std::path::Path;

use oxc_span::Span;

use super::mlir_str;
use crate::diagnostics::{LineIndex, SourceLine};

pub(super) struct Locations {
    file: String,
    lines: LineIndex,
    origin: Option<String>,
}

impl Locations {
    pub(super) fn new(path: &Path, source: &str) -> Self {
        Self {
            file: mlir_str(path.as_os_str().as_encoded_bytes()),
            lines: LineIndex::new(source),
            origin: None,
        }
    }

    pub(super) fn generated(&self, span: Span, kind: &'static str) -> Self {
        Self {
            file: String::new(),
            lines: LineIndex::new(""),
            origin: Some(format!("\"{kind}\"({})", self.at(span))),
        }
    }

    pub(super) fn at(&self, span: Span) -> Location<'_> {
        if let Some(origin) = &self.origin {
            return Location::Generated(origin);
        }
        let (line, column) = self.lines.location(span.start as usize);
        Location::File(&self.file, line, column)
    }

    pub(super) fn source_line<'a>(&self, source: &'a str, span: Span) -> Option<SourceLine<'a>> {
        self.origin
            .is_none()
            .then(|| self.lines.source_line(source, span.start as usize))
    }
}

#[derive(Clone, Copy)]
pub(super) enum Location<'a> {
    File(&'a str, usize, usize),
    Generated(&'a str),
    Named(&'static str),
}

impl Location<'_> {
    pub(super) fn op(self, out: &mut String, text: impl fmt::Display) {
        let _ = writeln!(out, "{text} loc({self})");
    }

    /// Generated loader, wrapper and matcher templates have one dyn
    /// instruction per line. Their non-dyn instructions can include
    /// multiline syntax (e.g. cf.switch destinations).
    pub(super) fn template(self, out: &mut String, text: &str) {
        for line in text.lines() {
            let instruction = line.trim_start();
            let operation = if instruction.starts_with('%') {
                instruction
                    .split_once(" = ")
                    .map_or("", |(_, operation)| operation)
            } else {
                instruction
            };
            if operation.starts_with("dyn.") {
                self.op(out, line);
            } else {
                let _ = writeln!(out, "{line}");
            }
        }
    }
}

impl fmt::Display for Location<'_> {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::File(file, line, column) => write!(f, "{file}:{line}:{column}"),
            Self::Generated(origin) => f.write_str(origin),
            Self::Named(name) => write!(f, "\"{name}\""),
        }
    }
}
