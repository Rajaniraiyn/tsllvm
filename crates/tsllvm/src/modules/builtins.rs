//! Native module exports link through the same export resolution as source modules.

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Intrinsic {
    Console(&'static str),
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

pub(crate) fn console_method(name: &str) -> Option<Intrinsic> {
    CONSOLE_EXPORTS
        .iter()
        .find_map(|&(key, intrinsic)| (name == key).then_some(intrinsic))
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
