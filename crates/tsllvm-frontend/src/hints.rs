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
    Lie(Lies),
}

macro_rules! families {
    ($($family:ident => $name:literal,)*) => {
        /// A hint family: one kind of fact that hints can predict. Each family
        /// registers a lie generator in [`Family::lie`], so
        /// `TSLLVM_HINTS=lie:<family>` can test a wrong prediction for it alone.
        #[derive(Clone, Copy, PartialEq, Eq, Debug)]
        pub(crate) enum Family {
            $($family,)*
        }

        impl Family {
            pub(crate) const ALL: &[Self] = &[$(Self::$family,)*];

            pub(crate) fn name(self) -> &'static str {
                match self {
                    $(Self::$family => $name,)*
                }
            }
        }
    };
}

families! {
    Scalar => "scalar",
    Property => "property",
    Element => "element",
    Enum => "enum",
}

/// A wrong prediction for one site, built from what the site would be
/// predicted with correct hints.
#[derive(Clone, Copy)]
pub(crate) enum Lie {
    Scalar(Hint),
    Property(PropertyHint),
    Element(ElementHint),
}

type LieGenerator = fn(Lie) -> Lie;

impl Family {
    fn parse(name: &str) -> Option<Self> {
        Self::ALL
            .iter()
            .copied()
            .find(|family| family.name() == name)
    }

    /// The lie generator for this family. A family without one fails
    /// `every_family_has_a_lie_generator`.
    fn lie(self) -> Option<LieGenerator> {
        match self {
            // Predict Number even at sites whose type would be unknown.
            Self::Scalar => Some(|_| Lie::Scalar(Hint::Number)),
            // Predict a slot past every shape and a Number value.
            Self::Property => Some(|_| {
                Lie::Property(PropertyHint {
                    slot: u32::MAX,
                    value: Some(Hint::Number),
                    readonly: true,
                })
            }),
            // Predict an element kind no array has, holding Numbers.
            Self::Element => Some(|_| {
                Lie::Element(ElementHint {
                    kind: u32::MAX,
                    value: Hint::Number,
                })
            }),
            // Predict the other enum category: String for a numeric enum.
            Self::Enum => Some(|lie| match lie {
                Lie::Scalar(Hint::String) => Lie::Scalar(Hint::Number),
                Lie::Scalar(_) => Lie::Scalar(Hint::String),
                other => other,
            }),
        }
    }

    fn generate(self, truth: Lie) -> Lie {
        self.lie()
            .unwrap_or_else(|| panic!("hint family {} has no lie generator", self.name()))(
            truth
        )
    }
}

/// Deliberately wrong predictions for the selected families.
pub(crate) struct Lies {
    families: Vec<Family>,
    projections: Projections,
    // Sites predicted from an enum annotation, with their true category.
    enums: HashMap<Span, Hint>,
}

impl Lies {
    fn applies(&self, family: Family) -> bool {
        self.families.contains(&family)
    }

    fn scalar(&self, span: Span) -> Option<Hint> {
        let lie = if let Some(&truth) = self.enums.get(&span).filter(|_| self.applies(Family::Enum))
        {
            Family::Enum.generate(Lie::Scalar(truth))
        } else if self.applies(Family::Scalar) {
            Family::Scalar.generate(Lie::Scalar(Hint::Any))
        } else {
            return None;
        };
        match lie {
            Lie::Scalar(hint) => Some(hint),
            _ => None,
        }
    }

    fn property(&self, span: Span) -> Option<PropertyHint> {
        if !self.applies(Family::Property) {
            return None;
        }
        let truth = *self.projections.properties.get(&span)?;
        match Family::Property.generate(Lie::Property(truth)) {
            Lie::Property(hint) => Some(hint),
            _ => None,
        }
    }

    fn element(&self, span: Span) -> Option<ElementHint> {
        if !self.applies(Family::Element) {
            return None;
        }
        let truth = *self.projections.elements.get(&span)?;
        match Family::Element.generate(Lie::Element(truth)) {
            Lie::Element(hint) => Some(hint),
            _ => None,
        }
    }
}

/// Parse a `TSLLVM_HINTS` lie mode: `lie` selects every family and
/// `lie:<family>` selects one.
fn lie_families(mode: &str) -> Option<Vec<Family>> {
    match mode.strip_prefix("lie")? {
        "" => Some(Family::ALL.to_vec()),
        family => Some(vec![Family::parse(family.strip_prefix(':')?)?]),
    }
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
            Ok(mode) if mode.starts_with("lie") => {
                let Some(families) = lie_families(mode) else {
                    let names: Vec<_> = Family::ALL.iter().map(|f| f.name()).collect();
                    eprintln!(
                        "warning: TSLLVM_HINTS={mode} names no hint family; expected lie or lie:{{{}}}",
                        names.join(",")
                    );
                    return Self::Off;
                };
                let enums =
                    if families.contains(&Family::Enum) && program.source_type.is_typescript() {
                        annotations::enum_sites(program, scoping)
                    } else {
                        HashMap::new()
                    };
                Self::Lie(Lies {
                    families,
                    projections: projection_hints(program, scoping),
                    enums,
                })
            }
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
            Self::Lie(lies) => lies
                .scalar(span)
                .or_else(|| lies.property(span)?.value)
                .or_else(|| Some(lies.element(span)?.value)),
        }
    }

    pub(crate) fn property(&self, span: Span) -> Option<PropertyHint> {
        match self {
            Self::Off => None,
            Self::Predictions(hints) => hints.projections.properties.get(&span).copied(),
            Self::Lie(lies) => lies.property(span),
        }
    }

    pub(crate) fn element(&self, span: Span) -> Option<ElementHint> {
        match self {
            Self::Off => None,
            Self::Predictions(hints) => hints.projections.elements.get(&span).copied(),
            Self::Lie(lies) => lies.element(span),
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
            include_str!("ts-hints.ts"),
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_family_has_a_lie_generator() {
        let missing: Vec<_> = Family::ALL
            .iter()
            .filter(|family| family.lie().is_none())
            .map(|family| family.name())
            .collect();
        assert!(
            missing.is_empty(),
            "hint families without a lie generator: {missing:?}"
        );
    }

    #[test]
    fn lie_modes_select_families() {
        assert_eq!(lie_families("lie").as_deref(), Some(Family::ALL));
        for &family in Family::ALL {
            let mode = format!("lie:{}", family.name());
            assert_eq!(lie_families(&mode), Some(vec![family]));
        }
        assert_eq!(lie_families("lie:"), None);
        assert_eq!(lie_families("lie:receiver"), None);
        assert_eq!(lie_families("liescalar"), None);
        assert_eq!(lie_families("on"), None);
    }

    #[test]
    fn each_lie_differs_from_the_truth() {
        let property = PropertyHint {
            slot: 0,
            value: Some(Hint::Number),
            readonly: false,
        };
        let element = ElementHint {
            kind: 0,
            value: Hint::Number,
        };
        for &family in Family::ALL {
            let wrong = match family {
                Family::Scalar => matches!(
                    family.generate(Lie::Scalar(Hint::String)),
                    Lie::Scalar(Hint::Number)
                ),
                Family::Property => matches!(
                    family.generate(Lie::Property(property)),
                    Lie::Property(PropertyHint { slot, .. }) if slot != property.slot
                ),
                Family::Element => matches!(
                    family.generate(Lie::Element(element)),
                    Lie::Element(ElementHint { kind, .. }) if kind != element.kind
                ),
                Family::Enum => {
                    matches!(
                        family.generate(Lie::Scalar(Hint::Number)),
                        Lie::Scalar(Hint::String)
                    ) && matches!(
                        family.generate(Lie::Scalar(Hint::String)),
                        Lie::Scalar(Hint::Number)
                    )
                }
            };
            assert!(wrong, "the {} lie repeats the truth", family.name());
        }
    }
}
