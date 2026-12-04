//! Shared parsing and native matcher construction for RegExp constructor input.
use super::*;
use oxc_allocator::Allocator;
use oxc_regular_expression::ast::Pattern;
use oxc_regular_expression::{ConstructorParser, Options};

pub struct CompiledMatcher {
    pub graph: ir::Graph,
    pub registers: usize,
    pub captures: usize,
    pub states: usize,
    pub names: Vec<u8>,
    /// The units a match can start with, when they can be bounded.
    pub start_units: Option<first::StartUnits>,
}

impl CompiledMatcher {
    pub fn from_pattern(pattern: &Pattern<'_>, flags: RegExpFlags) -> Result<Self> {
        let captures = matcher::Captures::collect(&pattern.body);
        let names = captures
            .names
            .iter()
            .flat_map(|name| name.unwrap_or("").bytes().chain([0]))
            .collect();
        let count = captures.names.len();
        let (graph, registers, states) = matcher::Matcher::compile(pattern, flags, captures)?;
        let start_units = first::start_units(
            pattern,
            matcher::Mode {
                flags,
                backward: false,
            },
        );
        Ok(Self {
            graph,
            registers,
            captures: count,
            states,
            names,
            start_units,
        })
    }
}

pub enum ConstructorError {
    Syntax(Vec<u16>),
    Unsupported(PatternError),
}

pub fn compile_constructor(
    source: &[u16],
    flag_text: &[u16],
) -> std::result::Result<(RegExpFlags, CompiledMatcher), ConstructorError> {
    let Some(flags) = parse_flags(flag_text) else {
        return Err(ConstructorError::Syntax(
            "Invalid flags supplied to RegExp constructor '"
                .encode_utf16()
                .chain(flag_text.iter().copied())
                .chain([u16::from(b'\'')])
                .collect(),
        ));
    };

    compile_pattern(source, flags).map(|matcher| (flags, matcher))
}

pub fn compile_pattern(
    source: &[u16],
    flags: RegExpFlags,
) -> std::result::Result<CompiledMatcher, ConstructorError> {
    let pattern_text = quote_units(source);
    let flag_units: Vec<_> = canonical_flags(flags).collect();
    let flags_text = quote_units(&flag_units);
    let allocator = Allocator::default();
    let pattern = ConstructorParser::new(
        &allocator,
        &pattern_text,
        Some(&flags_text),
        Options::default(),
    )
    .parse()
    .map_err(|error| {
        // quote_units inserts an opening quote and six bytes per UTF-16 unit.
        let unit_offset = error
            .labels
            .first()
            .and_then(|label| label.offset().checked_sub(1))
            .map(|offset| offset as usize / 6);
        let Some(reason) = syntax_error_reason(&error.message, source, unit_offset) else {
            return ConstructorError::Unsupported(PatternError {
                span: Span::default(),
                message: format!(
                    "not supported yet: RegExp constructor pattern syntax error ({error})"
                ),
            });
        };
        ConstructorError::Syntax(
            "Invalid regular expression: /"
                .encode_utf16()
                .chain(source.iter().copied())
                .chain([u16::from(b'/')])
                .chain(canonical_flags(flags))
                .chain(": ".encode_utf16())
                .chain(reason.encode_utf16())
                .collect(),
        )
    })?;
    CompiledMatcher::from_pattern(&pattern, flags).map_err(ConstructorError::Unsupported)
}

const FLAGS: [(u8, RegExpFlags); 8] = [
    (b'd', RegExpFlags::D),
    (b'g', RegExpFlags::G),
    (b'i', RegExpFlags::I),
    (b'm', RegExpFlags::M),
    (b's', RegExpFlags::S),
    (b'u', RegExpFlags::U),
    (b'v', RegExpFlags::V),
    (b'y', RegExpFlags::Y),
];

fn canonical_flags(flags: RegExpFlags) -> impl Iterator<Item = u16> {
    FLAGS
        .into_iter()
        .filter_map(move |(letter, flag)| flags.contains(flag).then_some(u16::from(letter)))
}

fn parse_flags(flags: &[u16]) -> Option<RegExpFlags> {
    let mut mask = RegExpFlags::empty();
    for &unit in flags {
        let (_, flag) = FLAGS
            .iter()
            .find(|(letter, _)| u16::from(*letter) == unit)?;
        if mask.contains(*flag) {
            return None;
        }
        mask.insert(*flag);
    }
    (!mask.contains(RegExpFlags::U | RegExpFlags::V)).then_some(mask)
}

fn quote_units(units: &[u16]) -> String {
    let mut source = String::from("\"");
    for unit in units {
        let _ = write!(source, "\\u{unit:04x}");
    }
    source.push('"');
    source
}

pub fn wtf8(units: &[u16]) -> Vec<u8> {
    let mut result = Vec::new();
    for cp in char::decode_utf16(units.iter().copied()) {
        match cp {
            Ok(cp) => result.extend_from_slice(cp.encode_utf8(&mut [0; 4]).as_bytes()),
            Err(error) => {
                let unit = error.unpaired_surrogate();
                result.extend([
                    0xed,
                    0x80 | ((unit >> 6) as u8 & 0x3f),
                    0x80 | (unit as u8 & 0x3f),
                ]);
            }
        }
    }
    result
}

fn syntax_error_reason(
    diagnostic: &str,
    source: &[u16],
    unit_offset: Option<usize>,
) -> Option<&'static str> {
    let reason = diagnostic.strip_prefix("Invalid regular expression: ")?;
    let remaining = unit_offset.and_then(|offset| source.get(offset..));
    Some(match reason {
        "Unterminated group"
        | "Unterminated capturing group"
        | "Unterminated ignore group"
        | "Unterminated lookaround assertion" => "Unterminated group",
        "Unterminated character class" => "Unterminated character class",
        "Unterminated capturing group name" | "Group specifier is empty" => {
            "Invalid capture group name"
        }
        "Duplicated capturing group names" => "Duplicate capture group name",
        "Character class range out of order" | "Character class atom range out of order" => {
            "Range out of order in character class"
        }
        "Numbers out of order in braced quantifier" => "numbers out of order in {} quantifier",
        "Invalid unicode escape sequence" => "Invalid Unicode escape",
        "Invalid escape sequence" | "Invalid extended atom escape"
            if remaining == Some(&[u16::from(b'\\')]) =>
        {
            "\\ at end of pattern"
        }
        "Invalid escape sequence" | "Invalid indexed reference" => "Invalid escape",
        "Invalid named reference" => "Invalid named capture referenced",
        "Duplicated modifier" | "Invalid modifiers" => "Repeated flag in flag group",
        "Empty modifiers" => "Invalid flag group",
        "Unknown modifiers" => "Invalid group",
        "Invalid character class with strings unicode property" => {
            "Negated character class may contain strings"
        }
        "Could not parse the entire pattern"
            if remaining.is_some_and(|units| units.starts_with(&[u16::from(b')')])) =>
        {
            "Unmatched ')'"
        }
        "Invalid braced quantifier" => "Incomplete quantifier",
        reason if reason.starts_with("Lone quantifier found") => "Nothing to repeat",
        _ => return None,
    })
}
