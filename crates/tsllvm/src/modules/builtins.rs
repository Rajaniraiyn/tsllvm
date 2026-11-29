//! Native module exports link through the same export resolution as source modules.

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub(crate) enum Intrinsic {
    Console(&'static str),
}

impl Intrinsic {
    pub(crate) fn attribute(self) -> String {
        match self {
            Self::Console("log") => String::new(),
            Self::Console(method) => format!(" {{method = #dyn.console_method<{method}>}}"),
        }
    }

    pub(crate) fn inspected(self, count: usize) -> std::ops::Range<usize> {
        let start = usize::from(matches!(self, Self::Console("assert"))).min(count);
        start..self.consumed(count)
    }

    pub(crate) fn consumed(self, count: usize) -> usize {
        match self {
            Self::Console("count" | "countReset") => count.min(1),
            Self::Console("groupEnd") => 0,
            _ => count,
        }
    }
}

pub(crate) struct Builtin {
    pub exports: &'static [(&'static str, Intrinsic)],
    pub default_is_module_object: bool,
}

const CONSOLE_EXPORTS: &[(&str, Intrinsic)] = &[
    ("log", Intrinsic::Console("log")),
    ("info", Intrinsic::Console("log")),
    ("debug", Intrinsic::Console("log")),
    ("error", Intrinsic::Console("error")),
    ("warn", Intrinsic::Console("error")),
    ("group", Intrinsic::Console("group")),
    ("groupCollapsed", Intrinsic::Console("group")),
    ("assert", Intrinsic::Console("assert")),
    ("groupEnd", Intrinsic::Console("groupEnd")),
    ("count", Intrinsic::Console("count")),
    ("countReset", Intrinsic::Console("countReset")),
];

pub(crate) fn console_method(name: &str) -> Option<(&'static str, Intrinsic)> {
    CONSOLE_EXPORTS
        .iter()
        .find_map(|&(key, intrinsic)| (name == key).then_some((key, intrinsic)))
}

static MODULES: &[(&str, Builtin)] = &[(
    "node:console",
    Builtin {
        exports: CONSOLE_EXPORTS,
        default_is_module_object: true,
    },
)];

pub(super) fn lookup(name: &str) -> Option<&'static Builtin> {
    MODULES
        .iter()
        .find_map(|(key, builtin)| (*key == name).then_some(builtin))
}
