//! Native module evaluation descriptors and top-level suspension.

use super::*;
use crate::modules::{Graph, ModuleId};

pub(super) fn register(out: &mut String, graph: &Graph, order: &[ModuleId]) {
    let _ = writeln!(out, "    dyn.module.allocate {}", graph.module_count());
    for &id in order {
        let commonjs = graph.is_commonjs(id);
        let body = if commonjs { "import" } else { "eval" };
        let dependencies = if commonjs {
            vec![]
        } else {
            graph.dependencies(id).collect::<Vec<_>>()
        };
        let tla = graph.has_top_level_await(id);
        let _ = writeln!(
            out,
            "    dyn.module.define {id}, @mod{id}.{body}, @mod{id}.prepare, {tla}, {commonjs}, {}",
            dependencies.len()
        );
        for (index, dependency) in dependencies.into_iter().enumerate() {
            let _ = writeln!(out, "    dyn.module.edge {id}, {index}, {dependency}");
        }
    }
}

pub(super) fn emit_loader(out: &mut String, graph: &Graph, id: ModuleId) {
    FunctionBuilder::dyn_value(&format!("mod{id}.prepare")).begin(out);
    let builtins = graph.static_builtins(id);
    for (index, &builtin) in builtins.iter().enumerate() {
        let link = graph.builtin_descriptor(builtin).link();
        let _ = writeln!(
            out,
            "    %builtin{index} = {link}
    %failed{index} = dyn.is_exception %builtin{index}
    cf.cond_br %failed{index}, ^error, ^next{index}
  ^next{index}:"
        );
    }
    out.push_str("    %undefined = dyn.undefined\n    return %undefined : !dyn.value\n");
    if !builtins.is_empty() {
        out.push_str("  ^error:\n    dyn.return_exception\n");
    }
    FunctionBuilder::end(out, None);
    if graph.is_commonjs(id) {
        return;
    }
    let prelink = graph.needs_commonjs_prelink(id);
    FunctionBuilder::dyn_value(&format!("mod{id}.load")).begin(out);
    if prelink {
        commonjs::prelink::emit_gate(out, id, "^link_error", "^linked");
    }
    let _ = writeln!(
        out,
        "    %result = dyn.module.require {id}, {}\n    return %result : !dyn.value",
        graph.reaches_top_level_await(id)
    );
    if prelink {
        out.push_str("  ^link_error:\n    return %linkedCjs : !dyn.value\n");
    }
    FunctionBuilder::end(out, None);
    FunctionBuilder::dyn_value(&format!("mod{id}.evaluate")).begin(out);
    if prelink {
        commonjs::prelink::emit_gate(out, id, "^link_error", "^linked");
    }
    let _ = writeln!(
        out,
        "    %result = dyn.module.evaluate {id}\n    return %result : !dyn.value"
    );
    if prelink {
        out.push_str("  ^link_error:\n    %error = dyn.take_exception\n    %rejected = dyn.async.rejected %error\n    return %rejected : !dyn.value\n");
    }
    FunctionBuilder::end(out, None);
}

impl FnGen<'_, '_, '_> {
    pub(in crate::codegen) fn module_await_location(&mut self, span: Span) {
        if !self.m.async_module_body(self.idx) {
            return;
        }
        let linked = self.m.linked.expect("async module");
        let url = linked.graph.url(linked.id);
        let source = self
            .m
            .locations
            .source_line(self.m.source, span)
            .expect("async module source line");
        let line = source.number;
        let text = source.text;
        let mut caret = String::new();
        for unit in source.prefix().encode_utf16() {
            caret.push(if unit == u16::from(b'\t') { '\t' } else { ' ' });
        }
        let warning = format!(
            "Warning: Detected unsettled top-level await at {url}:{line}\n{text}\n{caret}^\n\n\n\n"
        );
        self.line(format!(
            "dyn.module.await_location {}, {}",
            linked.id,
            mlir_str(warning.as_bytes())
        ));
    }

    pub(in crate::codegen) fn allows_await(&self) -> bool {
        self.m.fns[self.idx].is_async() || self.m.async_module_body(self.idx)
    }
}

impl Module<'_, '_> {
    pub(in crate::codegen) fn async_module_body(&self, idx: usize) -> bool {
        idx == 0
            && self
                .linked
                .is_some_and(|linked| linked.graph.has_top_level_await(linked.id))
    }
}
