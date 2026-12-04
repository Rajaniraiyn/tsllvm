//! Compile character predicates in the pattern's domain. For ignore-case sets,
//! close the operands under Canonicalize before taking v-mode complements.
use std::{collections::HashMap, sync::OnceLock};

use oxc_regular_expression::ast::*;

use super::{matcher::Mode, *};

type Range = (u32, u32);

#[derive(Default)]
pub(super) struct Set {
    pub ranges: Vec<Range>,
    pub strings: Vec<Vec<u32>>,
    pub empty_string: bool,
}

impl Set {
    fn ranges(ranges: impl Into<Vec<Range>>) -> Self {
        Self {
            ranges: ranges.into(),
            ..Self::default()
        }
    }

    fn word(&mut self, word: Vec<u32>, mode: Mode) {
        match word.as_slice() {
            [] => self.empty_string = true,
            &[cp] => self.ranges.push((cp, cp)),
            _ if mode.flags.contains(RegExpFlags::I) => {
                self.strings
                    .push(word.into_iter().map(|cp| canonicalize(cp, mode)).collect());
            }
            _ => self.strings.push(word),
        }
    }

    fn normalize(&mut self) {
        self.ranges.sort_unstable();
        let mut len = 0;
        for read in 0..self.ranges.len() {
            let (lo, hi) = self.ranges[read];
            if len > 0 && lo <= self.ranges[len - 1].1 + 1 {
                self.ranges[len - 1].1 = self.ranges[len - 1].1.max(hi);
            } else {
                self.ranges[len] = (lo, hi);
                len += 1;
            }
        }
        self.ranges.truncate(len);
        self.strings
            .sort_unstable_by(|a, b| b.len().cmp(&a.len()).then(a.cmp(b)));
        self.strings.dedup();
    }

    fn fold(&mut self, mode: Mode) {
        self.normalize();
        if !mode.flags.contains(RegExpFlags::I) {
            return;
        }
        let pairs = case_pairs(mode);
        let mut extra = Vec::new();
        for &(source, target) in pairs {
            if contains(&self.ranges, source) {
                extra.push((target, target));
            }
        }
        self.ranges.extend(extra);
        self.normalize();
        let mut aliases = Vec::new();
        for &(source, target) in pairs {
            if contains(&self.ranges, target) {
                aliases.push((source, source));
            }
        }
        self.ranges.extend(aliases);
        self.normalize();
    }

    fn negate(&mut self, mode: Mode) {
        let maximum = if mode.unicode() { 0x10ffff } else { 0xffff };
        self.ranges = difference(&[(0, maximum)], &self.ranges);
    }

    fn combine(&mut self, other: Self, kind: CharacterClassContentsKind) {
        use CharacterClassContentsKind::*;
        match kind {
            Union => {
                self.ranges.extend(other.ranges);
                self.strings.extend(other.strings);
                self.empty_string |= other.empty_string;
                self.normalize();
            }
            Intersection => {
                let complement = difference(&[(0, 0x10ffff)], &other.ranges);
                self.ranges = difference(&self.ranges, &complement);
                self.strings.retain(|word| other.strings.contains(word));
                self.empty_string &= other.empty_string;
            }
            Subtraction => {
                self.ranges = difference(&self.ranges, &other.ranges);
                self.strings.retain(|word| !other.strings.contains(word));
                self.empty_string &= !other.empty_string;
            }
        }
    }
}

pub(super) fn contains(ranges: &[Range], point: u32) -> bool {
    let index = ranges.partition_point(|&(_, hi)| hi < point);
    ranges.get(index).is_some_and(|&(lo, _)| lo <= point)
}

fn difference(ranges: &[Range], removed: &[Range]) -> Vec<Range> {
    let mut result = Vec::new();
    for &(mut lo, hi) in ranges {
        let start = removed.partition_point(|&(_, end)| end < lo);
        for &(begin, end) in &removed[start..] {
            if begin > hi {
                break;
            }
            if lo < begin {
                result.push((lo, begin - 1));
            }
            lo = end + 1;
            if lo > hi {
                break;
            }
        }
        if lo <= hi {
            result.push((lo, hi));
        }
    }
    result
}

const LINE_TERMINATORS: &[Range] = &[(10, 10), (13, 13), (0x2028, 0x2029)];
const WHITESPACE: &[Range] = &[
    (9, 13),
    (32, 32),
    (0xa0, 0xa0),
    (0x1680, 0x1680),
    (0x2000, 0x200a),
    (0x2028, 0x2029),
    (0x202f, 0x202f),
    (0x205f, 0x205f),
    (0x3000, 0x3000),
    (0xfeff, 0xfeff),
];

fn escape(kind: CharacterClassEscapeKind, mode: Mode) -> Set {
    use CharacterClassEscapeKind::*;
    let mut set = Set::ranges(match kind {
        D | NegativeD => vec![(48, 57)],
        S | NegativeS => WHITESPACE.to_vec(),
        W | NegativeW => vec![(48, 57), (65, 90), (95, 95), (97, 122)],
    });
    set.fold(mode);
    if matches!(kind, NegativeD | NegativeS | NegativeW) {
        set.negate(mode);
    }
    set
}

fn class(class: &CharacterClass<'_>, mode: Mode) -> Result<Set> {
    let mut set: Option<Set> = None;
    for item in &class.body {
        let operand = match item {
            CharacterClassContents::Character(c) => character(c.value, mode),
            CharacterClassContents::CharacterClassRange(r) => {
                let mut set = Set::ranges(vec![(r.min.value, r.max.value)]);
                set.fold(mode);
                set
            }
            CharacterClassContents::CharacterClassEscape(e) => escape(e.kind, mode),
            CharacterClassContents::UnicodePropertyEscape(e) => property(e, mode)?,
            CharacterClassContents::NestedCharacterClass(c) => self::class(c, mode)?,
            CharacterClassContents::ClassStringDisjunction(d) => {
                let mut set = Set::default();
                for string in &d.body {
                    set.word(string.body.iter().map(|c| c.value).collect(), mode);
                }
                set.fold(mode);
                set
            }
        };
        if let Some(set) = &mut set {
            set.combine(operand, class.kind);
        } else {
            set = Some(operand);
        }
    }
    let mut set = set.unwrap_or_default();
    if class.negative {
        set.negate(mode);
    }
    Ok(set)
}

fn character(point: u32, mode: Mode) -> Set {
    let mut set = Set::ranges(vec![(point, point)]);
    set.fold(mode);
    set
}

pub(super) fn for_term(term: &Term<'_>, mode: Mode) -> Result<Set> {
    Ok(match term {
        Term::Character(c) => character(c.value, mode),
        Term::CharacterClass(c) => class(c, mode)?,
        Term::CharacterClassEscape(e) => escape(e.kind, mode),
        Term::UnicodePropertyEscape(e) => property(e, mode)?,
        Term::Dot(_) => {
            let mut set = Set::ranges(LINE_TERMINATORS.to_vec());
            if mode.flags.contains(RegExpFlags::S) {
                set.ranges.clear();
            }
            set.negate(mode);
            set
        }
        _ => unreachable!("non-character term"),
    })
}

fn words(bytes: &[u8]) -> impl Iterator<Item = u32> {
    bytes
        .as_chunks::<4>()
        .0
        .iter()
        .copied()
        .map(u32::from_le_bytes)
}

fn case_pairs(mode: Mode) -> &'static [Range] {
    static PAIRS: OnceLock<[Vec<Range>; 2]> = OnceLock::new();
    &PAIRS.get_or_init(|| {
        let mut data = words(include_bytes!("case.bin"));
        std::array::from_fn(|_| {
            let len = data.next().unwrap();
            (0..len)
                .map(|_| (data.next().unwrap(), data.next().unwrap()))
                .collect()
        })
    })[usize::from(mode.unicode())]
}

pub(super) fn canonicalize(point: u32, mode: Mode) -> u32 {
    let pairs = case_pairs(mode);
    pairs
        .binary_search_by_key(&point, |&(source, _)| source)
        .map_or(point, |index| pairs[index].1)
}

fn property(property: &UnicodePropertyEscape<'_>, mode: Mode) -> Result<Set> {
    static INDEX: OnceLock<HashMap<&str, (usize, usize)>> = OnceLock::new();
    static ALIASES: OnceLock<HashMap<&str, &str>> = OnceLock::new();
    let index = INDEX.get_or_init(|| {
        include_str!("properties.tsv")
            .lines()
            .map(|line| {
                let (key, range) = line.split_once('\t').unwrap();
                let (offset, size) = range.split_once('\t').unwrap();
                (key, (offset.parse().unwrap(), size.parse().unwrap()))
            })
            .collect()
    });
    let aliases = ALIASES.get_or_init(|| {
        include_str!("aliases.tsv")
            .lines()
            .map(|line| line.split_once('\t').unwrap())
            .collect()
    });
    let alias = |name| aliases.get(name).copied().unwrap_or(name);
    let lookup = |group, name| {
        let key = format!("{group}={name}");
        let canonical = aliases.get(key.as_str()).copied().unwrap_or(name);
        index.get(format!("{group}={canonical}").as_str())
    };
    let name = alias(property.name.as_str());
    let entry = if let Some(value) = &property.value {
        lookup(name, value.as_str())
    } else {
        index.get(name).or_else(|| lookup("General_Category", name))
    };
    let Some(&(offset, size)) = entry else {
        return unsupported(
            property.span,
            &format!("RegExp Unicode property {}", property.name),
        );
    };
    let mut data = words(&include_bytes!("properties.bin")[offset..offset + size]);
    let count = data.next().unwrap();
    let mut set = Set::ranges(
        (0..count)
            .map(|_| (data.next().unwrap(), data.next().unwrap()))
            .collect::<Vec<_>>(),
    );
    while let Some(len) = data.next() {
        set.word(data.by_ref().take(len as usize).collect(), mode);
    }
    let fold_after_negation = !mode.flags.contains(RegExpFlags::V);
    if property.negative && fold_after_negation {
        set.normalize();
        set.negate(mode);
    }
    set.fold(mode);
    if property.negative && !fold_after_negation {
        set.negate(mode);
    }
    Ok(set)
}

/// Whether reading `unit` can satisfy a character test against `ranges`.
/// The runtime tests the canonical form under ignore-case.
pub(super) fn admits(ranges: &[Range], unit: u32, mode: Mode) -> bool {
    contains(ranges, unit)
        || (mode.flags.contains(RegExpFlags::I) && contains(ranges, canonicalize(unit, mode)))
}

/// Whether some code unit at or above `bound` can satisfy the test.
pub(super) fn admits_above(ranges: &[Range], bound: u32, mode: Mode) -> bool {
    ranges.last().is_some_and(|&(_, hi)| hi >= bound)
        || (mode.flags.contains(RegExpFlags::I)
            && case_pairs(mode)
                .iter()
                .any(|&(source, target)| source >= bound && contains(ranges, target)))
}
