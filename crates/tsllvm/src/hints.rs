//! Advisory types from source annotations and the optional one-shot checker.
mod annotations;
mod elements;
mod enums;
use elements::ElementHint;
mod properties;
use std::collections::HashMap;
use std::io::Write as _;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

use oxc_ast::ast::Program;
use oxc_semantic::Scoping;
use oxc_span::Span;
use serde::Deserialize;

#[derive(Clone, Copy, PartialEq, Eq, Deserialize)]
#[serde(rename_all = "snake_case")]
pub(crate) enum Hint {
    Any,
    Number,
    IntLike,
    String,
    Boolean,
    Bigint,
    Function,
    Object,
}

impl Hint {
    pub(crate) fn spelling(self) -> &'static str {
        match self {
            Self::Any => "any",
            Self::Number => "number",
            Self::IntLike => "int_like",
            Self::String => "string",
            Self::Boolean => "boolean",
            Self::Bigint => "bigint",
            Self::Function => "function",
            Self::Object => "object",
        }
    }

    pub(crate) fn is_numeric(self) -> bool {
        matches!(self, Self::Number | Self::IntLike)
    }
}

#[derive(Clone, Copy)]
pub(crate) struct PropertyHint {
    pub(crate) slot: u32,
    pub(crate) value: Option<Hint>,
    pub(crate) readonly: bool,
}

#[derive(Default)]
pub(crate) struct Projections {
    properties: HashMap<Span, PropertyHint>,
    elements: HashMap<Span, ElementHint>,
}

#[derive(Default)]
pub(crate) struct Predictions {
    scalar: HashMap<Span, Hint>,
    projections: Projections,
}

#[derive(Default)]
pub(crate) enum Hints {
    #[default]
    Off,
    Predictions(Predictions),
    // Deliberately suggest Number even at sites whose type would be unknown.
    Lie(Projections),
}

impl Hints {
    pub(crate) fn for_file(
        path: &Path,
        source: &str,
        program: &Program<'_>,
        scoping: &Scoping,
    ) -> Self {
        let mode = std::env::var("TSLLVM_HINTS");
        match mode.as_deref() {
            Ok("on" | "ast") => {
                let mut table = if mode.as_deref() == Ok("on") {
                    query(path, source).unwrap_or_default()
                } else {
                    HashMap::new()
                };
                if program.source_type.is_typescript() {
                    annotations::collect(program, scoping, &mut table);
                }
                Self::Predictions(Predictions {
                    scalar: table,
                    projections: projection_hints(program, scoping),
                })
            }
            Ok("lie") => Self::Lie(projection_hints(program, scoping)),
            _ => Self::Off,
        }
    }

    pub(crate) fn get(&self, span: Span) -> Option<Hint> {
        match self {
            Self::Off => None,
            Self::Predictions(hints) => hints
                .scalar
                .get(&span)
                .copied()
                .or_else(|| self.property(span)?.value)
                .or_else(|| Some(self.element(span)?.value)),
            Self::Lie(_) => Some(Hint::Number),
        }
    }

    pub(crate) fn property(&self, span: Span) -> Option<PropertyHint> {
        match self {
            Self::Off => None,
            Self::Predictions(hints) => hints.projections.properties.get(&span).copied(),
            Self::Lie(hints) => hints.properties.get(&span).map(|_| PropertyHint {
                slot: u32::MAX,
                value: Some(Hint::Number),
                readonly: true,
            }),
        }
    }

    pub(crate) fn element(&self, span: Span) -> Option<ElementHint> {
        match self {
            Self::Off => None,
            Self::Predictions(hints) => hints.projections.elements.get(&span).copied(),
            Self::Lie(hints) => hints.elements.get(&span).map(|_| ElementHint {
                kind: u32::MAX,
                value: Hint::Number,
            }),
        }
    }
}

fn projection_hints(program: &Program<'_>, scoping: &Scoping) -> Projections {
    if program.source_type.is_typescript() {
        properties::collect(program, scoping)
    } else {
        Projections::default()
    }
}

#[derive(Deserialize)]
struct FileHints {
    file: PathBuf,
    spans: Vec<(u32, u32, Hint)>,
}

fn query(path: &Path, source: &str) -> Option<HashMap<Span, Hint>> {
    let path = std::path::absolute(path).ok()?;
    let mut child = Command::new("node")
        .args([
            "--input-type=module-typescript",
            "-e",
            include_str!("../../../scripts/ts-hints.ts"),
        ])
        .arg(&path)
        .env_remove("NODE_OPTIONS")
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .spawn()
        .ok()?;
    let written = child.stdin.take()?.write_all(source.as_bytes());
    let output = child.wait_with_output().ok()?;
    if written.is_err() || !output.status.success() {
        return None;
    }
    let checked: FileHints = serde_json::from_slice(&output.stdout).ok()?;
    if checked.file != path {
        return None;
    }
    Some(
        checked
            .spans
            .into_iter()
            .filter(|&(start, end, _)| {
                start < end
                    && source.is_char_boundary(start as usize)
                    && source.is_char_boundary(end as usize)
            })
            .map(|(start, end, hint)| (Span::new(start, end), hint))
            .collect(),
    )
}
