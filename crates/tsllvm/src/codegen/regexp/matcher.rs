//! Build the ordered matcher CFG. Each choice stores a continuation and the
//! current registers. Failure restores those registers before resuming its CFG.
use super::*;
use oxc_regular_expression::ast::*;
use std::collections::BTreeMap;

#[derive(Clone, Copy)]
pub(super) struct Mode {
    pub flags: RegExpFlags,
    pub backward: bool,
}

impl Mode {
    pub fn unicode(self) -> bool {
        self.flags.intersects(RegExpFlags::U | RegExpFlags::V)
    }

    fn bits(self) -> u64 {
        u64::from(self.unicode())
            | (u64::from(self.backward) << 1)
            | (u64::from(self.flags.contains(RegExpFlags::I)) << 2)
            | (u64::from(self.flags.contains(RegExpFlags::M)) << 3)
    }
}

pub(super) struct Captures<'a> {
    by_span: HashMap<u32, usize>,
    pub names: Vec<Option<&'a str>>,
}

impl<'a> Captures<'a> {
    pub fn collect(pattern: &Disjunction<'a>) -> Self {
        let mut result = Self {
            by_span: HashMap::new(),
            names: Vec::new(),
        };
        visit_groups(pattern, &mut |group| {
            result
                .names
                .push(group.name.as_ref().map(|name| name.as_str()));
            result.by_span.insert(group.span.start, result.names.len());
        });
        result
    }
}

fn visit_groups<'a>(disjunction: &Disjunction<'a>, visit: &mut impl FnMut(&CapturingGroup<'a>)) {
    for alternative in &disjunction.body {
        for term in &alternative.body {
            visit_term_groups(term, visit);
        }
    }
}

fn visit_term_groups<'a>(term: &Term<'a>, visit: &mut impl FnMut(&CapturingGroup<'a>)) {
    match term {
        Term::CapturingGroup(group) => {
            visit(group);
            visit_groups(&group.body, visit);
        }
        Term::IgnoreGroup(group) => visit_groups(&group.body, visit),
        Term::LookAroundAssertion(assertion) => visit_groups(&assertion.body, visit),
        Term::Quantifier(q) => visit_term_groups(&q.body, visit),
        _ => {}
    }
}

// A state in this subset is fully determined by the CFG block and the
// input offset. Repetitions consume one character per iteration, so no
// capture, progress or general counter register is needed.
fn regular(body: &Disjunction<'_>) -> bool {
    fn consuming(term: &Term<'_>) -> bool {
        match term {
            Term::Character(_) | Term::Dot(_) | Term::CharacterClassEscape(_) => true,
            Term::UnicodePropertyEscape(property) => !property.strings,
            Term::CharacterClass(class) => !class.strings,
            Term::IgnoreGroup(group) => group
                .body
                .body
                .iter()
                .all(|alt| alt.body.iter().any(consuming)),
            Term::Quantifier(q) => q.min > 0 && consuming(&q.body),
            _ => false,
        }
    }

    fn term_is_regular(term: &Term<'_>) -> bool {
        match term {
            Term::BoundaryAssertion(_) => true,
            Term::IgnoreGroup(group) => regular(&group.body),
            Term::Quantifier(q) => {
                matches!((q.min, q.max), (0 | 1, None) | (0, Some(1)))
                    && consuming(&q.body)
                    && term_is_regular(&q.body)
            }
            term => consuming(term),
        }
    }

    body.body
        .iter()
        .all(|alternative| alternative.body.iter().all(term_is_regular))
}

#[derive(Default)]
struct Trie {
    terminal: bool,
    children: BTreeMap<u32, Trie>,
}

impl Trie {
    fn insert(&mut self, points: impl Iterator<Item = u32>) {
        let mut node = self;
        for point in points {
            node = node.children.entry(point).or_default();
        }
        node.terminal = true;
    }
}

pub(super) struct Matcher<'a> {
    captures: Captures<'a>,
    registers: usize,
    regular: bool,
    visited_states: usize,
    blocks: Vec<String>,
    resumptions: Vec<usize>,
}

impl<'a> Matcher<'a> {
    pub fn compile(
        pattern: &Pattern<'a>,
        flags: RegExpFlags,
        name: &str,
        captures: Captures<'a>,
    ) -> Result<(String, usize, usize)> {
        let mut matcher = Self {
            registers: 2 + 2 * captures.names.len(),
            regular: regular(&pattern.body),
            visited_states: 0,
            captures,
            blocks: Vec::new(),
            resumptions: Vec::new(),
        };
        let done = matcher.block("return %yes : i32\n".into());
        let entry = matcher.disjunction(
            &pattern.body,
            done,
            Mode {
                flags,
                backward: false,
            },
        )?;
        let mut out = format!(
            "func.func private @{name}(%rx: !llvm.ptr) -> i32 {{\n    %zero = arith.constant 0 : i64\n    %yes = arith.constant 1 : i32\n    %no = arith.constant 0 : i32\n    cf.br ^r{entry}\n"
        );
        for (id, block) in matcher.blocks.iter().enumerate() {
            let _ = writeln!(out, "  ^r{id}:\n{block}");
        }
        if matcher.resumptions.is_empty() {
            out.push_str("  ^fail:\n    return %no : i32\n");
        } else {
            out.push_str(
                "  ^fail:\n    %resume = dyn.regexp.step \"pop\" %rx, %zero, %zero\n    cf.switch %resume : i64, [\n      default: ^miss",
            );
            for target in matcher.resumptions {
                let _ = write!(out, ",\n      {target}: ^r{target}");
            }
            out.push_str("\n    ]\n  ^miss:\n    return %no : i32\n");
        }
        out.push_str("}\n");
        Ok((out, matcher.registers, matcher.visited_states))
    }

    fn block(&mut self, body: String) -> usize {
        let id = self.blocks.len();
        self.blocks.push(body);
        id
    }

    fn register(&mut self) -> usize {
        let id = self.registers;
        self.registers += 1;
        id
    }

    fn resume_at(&mut self, label: usize) {
        if !self.resumptions.contains(&label) {
            self.resumptions.push(label);
        }
    }

    fn disjunction(&mut self, body: &Disjunction<'a>, next: usize, mode: Mode) -> Result<usize> {
        let mut alternative = None;
        for branch in body.body.iter().rev() {
            let terms = &branch.body;
            let mut entry = next;
            for offset in 0..terms.len() {
                let index = if mode.backward {
                    offset
                } else {
                    terms.len() - 1 - offset
                };
                entry = self.term(&terms[index], entry, mode)?;
            }
            if let Some(other) = alternative {
                entry = self.choice(entry, other);
            }
            alternative = Some(entry);
        }
        Ok(alternative.unwrap_or(next))
    }

    fn choice(&mut self, preferred: usize, other: usize) -> usize {
        self.resume_at(other);
        let mut block = Block::new(self.blocks.len());
        block.effect("push", other as u64, 0);
        let choice = self.block(block.jump(preferred));
        if self.regular {
            let state = self.visited_states;
            self.visited_states += 1;
            let mut visit = Block::new(self.blocks.len());
            let first = visit.step("visit", state as u64, 0);
            self.block(visit.test(&first, choice))
        } else {
            choice
        }
    }

    fn regular_quantifier(&mut self, q: &Quantifier<'a>, next: usize, mode: Mode) -> Result<usize> {
        let loop_entry = self.block(String::new());
        let after = if q.max.is_none() { loop_entry } else { next };
        let atom = self.term(&q.body, after, mode)?;
        let (preferred, other) = if q.greedy { (atom, next) } else { (next, atom) };
        let choice = self.choice(preferred, other);
        self.blocks[loop_entry] = Block::new(loop_entry).jump(choice);
        Ok(if q.min == 1 { atom } else { choice })
    }

    fn term(&mut self, term: &Term<'a>, next: usize, mode: Mode) -> Result<usize> {
        let mut block = Block::new(self.blocks.len());
        let entry = match term {
            Term::CapturingGroup(group) => {
                let slot = self.captures.by_span[&group.span.start] * 2;
                let (start, end) = if mode.backward {
                    (slot + 1, slot)
                } else {
                    (slot, slot + 1)
                };
                block.save_position(end);
                let end_block = self.block(block.jump(next));
                let body = self.disjunction(&group.body, end_block, mode)?;
                let mut open = Block::new(self.blocks.len());
                open.save_position(start);
                self.block(open.jump(body))
            }
            Term::IgnoreGroup(group) => {
                let mut nested = mode;
                if let Some(modifiers) = &group.modifiers {
                    for (flag, modifier) in [
                        (RegExpFlags::I, Modifier::I),
                        (RegExpFlags::M, Modifier::M),
                        (RegExpFlags::S, Modifier::S),
                    ] {
                        if modifiers.enabling.contains(modifier) {
                            nested.flags.insert(flag);
                        }
                        if modifiers.disabling.contains(modifier) {
                            nested.flags.remove(flag);
                        }
                    }
                }
                self.disjunction(&group.body, next, nested)?
            }
            Term::Quantifier(q) if self.regular => self.regular_quantifier(q, next, mode)?,
            Term::Quantifier(q) => self.quantifier(q, next, mode)?,
            Term::LookAroundAssertion(look) => self.lookaround(look, next, mode)?,
            Term::IndexedReference(reference) => {
                let test = block.step("reference", u64::from(reference.index), mode.bits());
                self.block(block.test(&test, next))
            }
            Term::NamedReference(reference) => {
                // Duplicate names in disjoint alternatives can have at most one
                // participating capture. Each absent capture matches the empty string.
                let mut next = next;
                for index in (0..self.captures.names.len()).rev() {
                    if self.captures.names[index] == Some(reference.name.as_str()) {
                        let mut block = Block::new(self.blocks.len());
                        let test = block.step("reference", (index + 1) as u64, mode.bits());
                        next = self.block(block.test(&test, next));
                    }
                }
                next
            }
            Term::BoundaryAssertion(assertion) => {
                if assertion.kind as u64 > 3 {
                    return unsupported(assertion.span, "RegExp buffer assertions");
                }
                let test = block.step("assert", assertion.kind as u64, mode.bits());
                self.block(block.test(&test, next))
            }
            _ => {
                let set = super::sets::for_term(term, mode)?;
                self.class(set, next, mode)
            }
        };
        Ok(entry)
    }

    fn class(&mut self, set: super::sets::Set, next: usize, mode: Mode) -> usize {
        let mut entry = None;
        if set.empty_string {
            entry = Some(next);
        }
        if !set.ranges.is_empty() {
            let mut block = Block::new(self.blocks.len());
            let matched = block.character(&set.ranges, mode);
            if let Some(other) = entry {
                self.resume_at(other);
                // The empty alternative must restore the original index.
                let mut choice = Block::new(self.blocks.len() + 1);
                choice.effect("push", other as u64, 0);
                let consume = self.block(block.test(&matched, next));
                entry = Some(self.block(choice.jump(consume)));
            } else {
                entry = Some(self.block(block.test(&matched, next)));
            }
        }
        if !set.strings.is_empty() {
            let mut trie = Trie::default();
            for word in &set.strings {
                if mode.backward {
                    trie.insert(word.iter().rev().copied());
                } else {
                    trie.insert(word.iter().copied());
                }
            }
            let words = self.trie(trie, next, mode);
            entry = Some(match entry {
                Some(fallback) => self.choice(words, fallback),
                None => words,
            });
        }
        entry.unwrap_or_else(|| self.block("    cf.br ^fail\n".into()))
    }

    fn trie(&mut self, trie: Trie, next: usize, mode: Mode) -> usize {
        if trie.children.is_empty() {
            return next;
        }
        let children: Vec<_> = trie
            .children
            .into_iter()
            .map(|(point, child)| (point, self.trie(child, next, mode)))
            .collect();
        let mut block = Block::new(self.blocks.len());
        let cp = block.step("read", mode.bits(), 0);
        let _ = write!(block.text, "    cf.switch {cp} : i64, [default: ^fail");
        for (point, target) in children {
            let _ = write!(block.text, ", {point}: ^r{target}");
        }
        block.text.push_str("]\n");
        let entry = self.block(block.text);
        if trie.terminal {
            self.choice(entry, next)
        } else {
            entry
        }
    }

    fn lookaround(
        &mut self,
        look: &LookAroundAssertion<'a>,
        next: usize,
        mode: Mode,
    ) -> Result<usize> {
        use LookAroundAssertionKind::*;
        let backward = matches!(look.kind, Lookbehind | NegativeLookbehind);
        let negative = matches!(look.kind, NegativeLookahead | NegativeLookbehind);
        let position = self.register();
        let depth = self.register();
        let mut finish = Block::new(self.blocks.len());
        let saved_depth = finish.load(depth);
        finish.dynamic("truncate", &saved_depth, "%zero");
        let saved_position = finish.load(position);
        finish.store(0, &saved_position);
        let finish = self.block(if negative {
            finish.fail()
        } else {
            finish.jump(next)
        });
        let body = self.disjunction(&look.body, finish, Mode { backward, ..mode })?;
        let target = if negative {
            next
        } else {
            self.block("    cf.br ^fail\n".into())
        };
        self.resume_at(target);
        let mut begin = Block::new(self.blocks.len());
        begin.save_position(position);
        let size = begin.step("depth", 0, 0);
        begin.store(depth, &size);
        begin.effect("push", target as u64, 0);
        Ok(self.block(begin.jump(body)))
    }

    fn quantifier(&mut self, q: &Quantifier<'a>, next: usize, mode: Mode) -> Result<usize> {
        let counter = self.register();
        let position = self.register();

        let repeat = self.block(String::new());
        let mut advance = Block::new(self.blocks.len());
        let count = advance.load(counter);
        let min = advance.constant(q.min);
        let required = advance.compare("ult", &count, &min);
        let old = advance.load(position);
        let new = advance.load(0);
        let progress = advance.compare("ne", &old, &new);
        let can_continue = advance.value(format!("arith.ori {required}, {progress} : i1"));
        let one = advance.constant(1);
        let incremented = advance.value(format!("arith.addi {count}, {one} : i64"));
        advance.store(counter, &incremented);
        let advance = self.block(advance.branch(&can_continue, &format!("^r{repeat}"), "^fail"));
        let atom = self.term(&q.body, advance, mode)?;

        let mut inner_captures = Vec::new();
        visit_term_groups(&q.body, &mut |group| {
            inner_captures.push(self.captures.by_span[&group.span.start]);
        });
        let mut attempt = Block::new(self.blocks.len());
        if let (Some(first), Some(last)) = (inner_captures.first(), inner_captures.last()) {
            attempt.effect("clear", (first * 2) as u64, (last * 2 + 2) as u64);
        }
        attempt.save_position(position);
        let attempt = self.block(attempt.jump(atom));

        let (preferred, other) = if q.greedy {
            (attempt, next)
        } else {
            (next, attempt)
        };
        self.resume_at(other);
        let mut choice = Block::new(self.blocks.len());
        choice.effect("push", other as u64, 0);
        let choice = self.block(choice.jump(preferred));

        let mut decide = Block::new(self.blocks.len());
        let count = decide.load(counter);
        let min = decide.constant(q.min);
        let needs_more = decide.compare("ult", &count, &min);
        let decide =
            self.block(decide.branch(&needs_more, &format!("^r{attempt}"), &format!("^r{choice}")));
        let mut check = Block::new(repeat);
        self.blocks[repeat] = if let Some(max) = q.max {
            let count = check.load(counter);
            let max = check.constant(max);
            let at_limit = check.compare("uge", &count, &max);
            check.branch(&at_limit, &format!("^r{next}"), &format!("^r{decide}"))
        } else {
            check.jump(decide)
        };

        let mut entry = Block::new(self.blocks.len());
        entry.store(counter, "%zero");
        Ok(self.block(entry.jump(repeat)))
    }
}

struct Block {
    id: usize,
    count: usize,
    text: String,
}

impl Block {
    fn new(id: usize) -> Self {
        Self {
            id,
            count: 0,
            text: String::new(),
        }
    }

    fn value(&mut self, op: String) -> String {
        let result = format!("%r{}_{}", self.id, self.count);
        self.count += 1;
        let _ = writeln!(self.text, "    {result} = {op}");
        result
    }

    fn constant(&mut self, value: u64) -> String {
        if value == 0 {
            return "%zero".into();
        }
        self.value(format!("arith.constant {} : i64", value as i64))
    }

    fn dynamic(&mut self, op: &str, a: &str, b: &str) -> String {
        self.value(format!("dyn.regexp.step \"{op}\" %rx, {a}, {b}"))
    }

    fn step(&mut self, op: &str, a: u64, b: u64) -> String {
        let a = self.constant(a);
        let b = self.constant(b);
        self.dynamic(op, &a, &b)
    }

    fn effect(&mut self, op: &str, a: u64, b: u64) {
        self.step(op, a, b);
    }

    fn load(&mut self, register: usize) -> String {
        self.step("get", register as u64, 0)
    }

    fn store(&mut self, register: usize, value: &str) {
        let register = self.constant(register as u64);
        self.dynamic("set", &register, value);
    }

    fn save_position(&mut self, register: usize) {
        let position = self.load(0);
        self.store(register, &position);
    }

    fn character(&mut self, ranges: &[(u32, u32)], mode: Mode) -> String {
        let data: Vec<_> = ranges
            .iter()
            .flat_map(|(lo, hi)| lo.to_le_bytes().into_iter().chain(hi.to_le_bytes()))
            .collect();
        self.value(format!(
            "dyn.regexp.character %rx, {}, {}",
            mlir_str(&data),
            mode.bits()
        ))
    }

    fn compare(&mut self, predicate: &str, a: &str, b: &str) -> String {
        self.value(format!("arith.cmpi {predicate}, {a}, {b} : i64"))
    }

    fn test(mut self, value: &str, yes: usize) -> String {
        let cond = self.compare("ne", value, "%zero");
        self.branch(&cond, &format!("^r{yes}"), "^fail")
    }

    fn branch(mut self, cond: &str, yes: &str, no: &str) -> String {
        let _ = writeln!(self.text, "    cf.cond_br {cond}, {yes}, {no}");
        self.text
    }

    fn jump(mut self, next: usize) -> String {
        let _ = writeln!(self.text, "    cf.br ^r{next}");
        self.text
    }

    fn fail(mut self) -> String {
        self.text.push_str("    cf.br ^fail\n");
        self.text
    }
}
