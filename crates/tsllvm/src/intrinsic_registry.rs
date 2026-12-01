//! Compiler metadata generated from the runtime's intrinsic manifest.

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
enum ConsoleFormatter {
    Log,
    Error,
    Assert,
    Group,
    GroupEnd,
    Count,
    CountReset,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
enum ConsoleArgs {
    All,
    AfterFirst,
    First,
    None,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub(crate) struct Intrinsic {
    pub(crate) id: usize,
    formatter: ConsoleFormatter,
    inspected: ConsoleArgs,
}

impl Intrinsic {
    pub(crate) fn attribute(self) -> String {
        let method = match self.formatter {
            ConsoleFormatter::Log => return String::new(),
            ConsoleFormatter::Error => "error",
            ConsoleFormatter::Assert => "assert",
            ConsoleFormatter::Group => "group",
            ConsoleFormatter::GroupEnd => "groupEnd",
            ConsoleFormatter::Count => "count",
            ConsoleFormatter::CountReset => "countReset",
        };
        format!(" {{method = #dyn.console_method<{method}>}}")
    }

    pub(crate) fn needs_runtime_dispatch(self, observed_realm: bool) -> bool {
        matches!(
            self.formatter,
            ConsoleFormatter::Count | ConsoleFormatter::CountReset
        ) || (observed_realm
            && matches!(
                self.formatter,
                ConsoleFormatter::Group | ConsoleFormatter::Assert
            ))
    }

    pub(crate) fn inspected(self, count: usize) -> std::ops::Range<usize> {
        let start = if self.inspected == ConsoleArgs::AfterFirst {
            count.min(1)
        } else {
            0
        };
        start..self.consumed(count)
    }

    pub(crate) fn consumed(self, count: usize) -> usize {
        match self.inspected {
            ConsoleArgs::First => count.min(1),
            ConsoleArgs::None => 0,
            ConsoleArgs::All | ConsoleArgs::AfterFirst => count,
        }
    }
}

#[derive(Clone, Copy)]
pub(crate) struct Constructor {
    pub id: usize,
    pub input: ConstructorInput,
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub(crate) enum ConstructorInput {
    Runtime,
    CompiledMatcher,
    CompiledSource,
}

#[derive(Clone, Copy)]
pub(crate) enum Member {
    Console(Intrinsic),
    Math { id: usize, limit: Option<usize> },
    Namespace(usize),
}

#[derive(Clone, Copy)]
pub(crate) struct Builtin {
    pub name: &'static str,
    pub id: usize,
    pub has_default: bool,
    pub property_alias: bool,
    pub dispatcher: bool,
    pub exports: &'static [&'static str],
}

impl Builtin {
    pub(crate) fn access(self, slot: usize) -> String {
        format!("dyn.builtin.get {}, {slot}", self.id)
    }

    pub(crate) fn link(self) -> String {
        format!("dyn.builtin.link {}", self.id)
    }

    pub(crate) fn require_property_alias(self) -> String {
        format!("dyn.builtin.get {}, -2", self.id)
    }
}

include!(concat!(env!("OUT_DIR"), "/intrinsic_registry.rs"));

pub(crate) fn console_method(name: &str) -> Option<Intrinsic> {
    match global_member("console", name)? {
        Member::Console(intrinsic) => Some(intrinsic),
        _ => None,
    }
}
