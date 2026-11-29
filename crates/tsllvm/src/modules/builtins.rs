//! Native module exports use the same registry as global intrinsics.

use std::sync::OnceLock;

pub(crate) const REGISTRY: &str = include_str!("../../../../runtime/tsllvm_intrinsics.def");

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub(crate) struct Intrinsic {
    pub(crate) id: usize,
    formatter: &'static str,
    inspected: &'static str,
}

impl Intrinsic {
    pub(crate) fn attribute(self) -> String {
        let method = match self.formatter {
            "LOG" => return String::new(),
            "ERROR" => "error",
            "ASSERT" => "assert",
            "GROUP" => "group",
            "GROUP_END" => "groupEnd",
            "COUNT" => "count",
            "COUNT_RESET" => "countReset",
            _ => unreachable!("unknown console formatter in intrinsic registry"),
        };
        format!(" {{method = #dyn.console_method<{method}>}}")
    }

    pub(crate) fn needs_runtime_dispatch(self, observed_realm: bool) -> bool {
        matches!(self.formatter, "COUNT" | "COUNT_RESET")
            || (observed_realm && matches!(self.formatter, "GROUP" | "ASSERT"))
    }

    pub(crate) fn inspected(self, count: usize) -> std::ops::Range<usize> {
        let start = if self.inspected == "AfterFirst" {
            count.min(1)
        } else {
            0
        };
        start..self.consumed(count)
    }

    pub(crate) fn consumed(self, count: usize) -> usize {
        match self.inspected {
            "First" => count.min(1),
            "None" => 0,
            "All" | "AfterFirst" => count,
            _ => unreachable!("unknown argument policy in intrinsic registry"),
        }
    }
}

pub(crate) struct Builtin {
    pub exports: Vec<(&'static str, Intrinsic)>,
    pub default_is_module_object: bool,
}

fn console_module() -> &'static Builtin {
    static MODULE: OnceLock<Builtin> = OnceLock::new();
    MODULE.get_or_init(|| Builtin {
        exports: REGISTRY
            .lines()
            .filter_map(|line| line.strip_prefix("CONSOLE(")?.strip_suffix(')'))
            .enumerate()
            .map(|(id, entry)| {
                let mut fields = entry.split(", ");
                let name = fields.next().expect("intrinsic name");
                let formatter = fields.next().expect("intrinsic formatter");
                let inspected = fields.next().expect("intrinsic argument policy");
                (
                    name,
                    Intrinsic {
                        id,
                        formatter,
                        inspected,
                    },
                )
            })
            .collect(),
        default_is_module_object: true,
    })
}

pub(crate) fn console_method(name: &str) -> Option<Intrinsic> {
    console_module()
        .exports
        .iter()
        .find_map(|&(key, intrinsic)| (name == key).then_some(intrinsic))
}

#[derive(Clone, Copy)]
pub(crate) struct Constructor {
    pub id: usize,
    pub needs_compiled_matcher: bool,
}

pub(crate) fn global_constructor(name: &str) -> Option<Constructor> {
    REGISTRY
        .lines()
        .filter_map(|line| line.strip_prefix("CONSTRUCTOR(")?.strip_suffix(')'))
        .enumerate()
        .find_map(|(index, entry)| {
            let (binding, _) = entry.split_once(',')?;
            (binding == name).then(|| Constructor {
                id: console_module().exports.len() + index,
                needs_compiled_matcher: entry.ends_with(", CompiledMatcher"),
            })
        })
}

pub(crate) fn global_namespace(name: &str) -> bool {
    REGISTRY
        .lines()
        .filter_map(|line| line.strip_prefix("NAMESPACE(")?.strip_suffix(')'))
        .any(|binding| binding == name)
}

pub(super) fn lookup(name: &str) -> Option<&'static Builtin> {
    (name == "node:console").then(console_module)
}
