//! The code units that can start a match. A search skips any start whose unit
//! is outside the set without running the matcher there, so the set must
//! contain every unit that the matcher could read first.
use super::{
    matcher::Mode,
    sets::{self, admits, admits_above},
};
use oxc_regular_expression::ast::*;

/// Units below 256 as a bitmap, then one byte that is nonzero when some unit
/// at or above 256 can start a match.
pub type StartUnits = [u8; 33];

#[derive(Clone, Copy)]
struct Units {
    low: [u64; 4],
    high: bool,
}

impl Units {
    const NONE: Self = Self {
        low: [0; 4],
        high: false,
    };

    fn union(&mut self, other: Self) {
        for (word, bits) in self.low.iter_mut().zip(other.low) {
            *word |= bits;
        }
        self.high |= other.high;
    }

    fn of(ranges: &[(u32, u32)], mode: Mode) -> Self {
        let mut units = Self::NONE;
        for unit in 0..256 {
            if admits(ranges, unit, mode) {
                units.low[unit as usize / 64] |= 1 << (unit % 64);
            }
        }
        units.high = admits_above(ranges, 256, mode);
        units
    }
}

/// What a sequence can start with. `None` means any unit; `nullable` means it
/// can match without reading a unit.
struct Prefix {
    units: Option<Units>,
    nullable: bool,
}

impl Prefix {
    const EMPTY: Self = Self {
        units: Some(Units::NONE),
        nullable: true,
    };
    const ANY: Self = Self {
        units: None,
        nullable: true,
    };
}

/// The start units of a pattern, or `None` when it can match the empty
/// string or its first read cannot be bounded.
pub(super) fn start_units(pattern: &Pattern<'_>, mode: Mode) -> Option<StartUnits> {
    let prefix = disjunction(&pattern.body, mode);
    if prefix.nullable {
        return None;
    }
    let units = prefix.units?;
    let mut bytes = [0; 33];
    for (chunk, word) in bytes.chunks_exact_mut(8).zip(units.low) {
        chunk.copy_from_slice(&word.to_le_bytes());
    }
    bytes[32] = u8::from(units.high);
    Some(bytes)
}

fn disjunction(body: &Disjunction<'_>, mode: Mode) -> Prefix {
    let mut result = Prefix {
        units: Some(Units::NONE),
        nullable: false,
    };
    for alternative in &body.body {
        let prefix = sequence(&alternative.body, mode);
        result.nullable |= prefix.nullable;
        result.units = match (result.units, prefix.units) {
            (Some(mut units), Some(other)) => {
                units.union(other);
                Some(units)
            }
            _ => None,
        };
    }
    result
}

fn sequence(terms: &[Term<'_>], mode: Mode) -> Prefix {
    let mut units = Units::NONE;
    for term in terms {
        let prefix = term_prefix(term, mode);
        let Some(other) = prefix.units else {
            return Prefix::ANY;
        };
        units.union(other);
        if !prefix.nullable {
            return Prefix {
                units: Some(units),
                nullable: false,
            };
        }
    }
    Prefix {
        units: Some(units),
        nullable: true,
    }
}

fn term_prefix(term: &Term<'_>, mode: Mode) -> Prefix {
    match term {
        Term::CapturingGroup(group) => disjunction(&group.body, mode),
        Term::IgnoreGroup(group) => disjunction(&group.body, mode.within(group)),
        Term::Quantifier(q) => {
            let body = term_prefix(&q.body, mode);
            Prefix {
                nullable: body.nullable || q.min == 0,
                ..body
            }
        }
        // Assertions read nothing at the start. Skipping them only widens
        // the set.
        Term::BoundaryAssertion(_) | Term::LookAroundAssertion(_) => Prefix::EMPTY,
        Term::IndexedReference(_) | Term::NamedReference(_) => Prefix::ANY,
        Term::Character(_)
        | Term::CharacterClass(_)
        | Term::CharacterClassEscape(_)
        | Term::UnicodePropertyEscape(_)
        | Term::Dot(_) => {
            let Ok(set) = sets::for_term(term, mode) else {
                return Prefix::ANY;
            };
            let mut units = Units::of(&set.ranges, mode);
            for word in &set.strings {
                if let Some(&first) = word.first() {
                    units.union(Units::of(&[(first, first)], mode));
                }
            }
            Prefix {
                units: Some(units),
                nullable: set.empty_string,
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use crate::{RegExpFlags, compile_pattern};

    fn units(source: &str, flags: RegExpFlags) -> Option<(String, bool)> {
        let source: Vec<u16> = source.encode_utf16().collect();
        let Ok(matcher) = compile_pattern(&source, flags) else {
            panic!("pattern did not compile");
        };
        let bytes = matcher.start_units?;
        let low = (0..256u32)
            .filter(|&unit| (bytes[unit as usize / 8] >> (unit % 8)) & 1 == 1)
            .map(|unit| char::from_u32(unit).unwrap())
            .collect();
        Some((low, bytes[32] != 0))
    }

    fn plain(source: &str) -> Option<(String, bool)> {
        units(source, RegExpFlags::empty())
    }

    #[test]
    fn first_reads_bound_the_start() {
        assert_eq!(plain("abc"), Some(("a".into(), false)));
        assert_eq!(plain("b|a"), Some(("ab".into(), false)));
        assert_eq!(plain("a?b+c"), Some(("ab".into(), false)));
        assert_eq!(plain("(?:x|(y))z"), Some(("xy".into(), false)));
        assert_eq!(plain("[0-2]"), Some(("012".into(), false)));
        assert_eq!(plain("é"), Some(("é".into(), false)));
        assert_eq!(plain("\u{100}"), Some((String::new(), true)));
    }

    #[test]
    fn assertions_read_nothing() {
        assert_eq!(plain("^a"), Some(("a".into(), false)));
        assert_eq!(plain("\\bfoo"), Some(("f".into(), false)));
        assert_eq!(plain("(?=x)a"), Some(("a".into(), false)));
        assert_eq!(plain("(?<!x)a"), Some(("a".into(), false)));
    }

    #[test]
    fn empty_matches_and_references_have_no_bound() {
        assert_eq!(plain("a*"), None);
        assert_eq!(plain("a|"), None);
        assert_eq!(plain("(?:)"), None);
        assert_eq!(plain("\\b"), None);
        assert_eq!(plain("(a)?\\1b"), None);
        assert_eq!(plain("(?<x>a)?\\k<x>b"), None);
    }

    #[test]
    fn ignore_case_admits_every_case_form() {
        assert_eq!(units("a", RegExpFlags::I), Some(("Aa".into(), false)));
        assert_eq!(plain("(?i:a)b"), Some(("Aa".into(), false)));
        // U+212A KELVIN SIGN folds to "k" in Unicode mode.
        assert_eq!(
            units("k", RegExpFlags::I | RegExpFlags::U),
            Some(("Kk".into(), true))
        );
        // U+017F folds to "s" in Unicode mode.
        assert_eq!(
            units("s", RegExpFlags::I | RegExpFlags::U),
            Some(("Ss".into(), true))
        );
    }

    #[test]
    fn unicode_reads_admit_surrogates() {
        assert_eq!(units("😀", RegExpFlags::U), Some((String::new(), true)));
        assert_eq!(units(".", RegExpFlags::U).map(|(_, high)| high), Some(true));
    }
}
