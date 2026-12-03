//! Native module evaluation descriptors and top-level suspension.

use super::*;
use crate::modules::{Graph, ModuleId};

pub(super) fn register(out: &mut String, graph: &Graph, order: &[ModuleId]) {
    let _ = writeln!(
        out,
        "    {dyn_op_module_allocate} {}",
        graph.module_count(),
        dyn_op_module_allocate = crate::dyn_ops::DynOp::ModuleAllocate
    );
    for &id in order {
        if graph.is_script(id) {
            continue;
        }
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
            "    {dyn_op_module_define} {id}, @mod{id}.{body}, @mod{id}.prepare, {tla}, {commonjs}, {}",
            dependencies.len(),
            dyn_op_module_define = crate::dyn_ops::DynOp::ModuleDefine
        );
        for (index, dependency) in dependencies.into_iter().enumerate() {
            let _ = writeln!(
                out,
                "    {dyn_op_module_edge} {id}, {index}, {dependency}",
                dyn_op_module_edge = crate::dyn_ops::DynOp::ModuleEdge
            );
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
    %failed{index} = {dyn_op_is_exception} %builtin{index}
    cf.cond_br %failed{index}, ^error, ^next{index}
  ^next{index}:",
            dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
        );
    }
    out.push_str(concat!(
        "    %undefined = ",
        dyn_op_name!(Undefined),
        "\n    return %undefined : !dyn.value\n"
    ));
    if !builtins.is_empty() {
        out.push_str(concat!(
            "  ^error:\n    ",
            dyn_op_name!(ReturnException),
            "\n"
        ));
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
        "    %result = {dyn_op_module_require} {id}, {}\n    return %result : !dyn.value",
        graph.reaches_top_level_await(id),
        dyn_op_module_require = crate::dyn_ops::DynOp::ModuleRequire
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
        "    %result = {dyn_op_module_evaluate} {id}\n    return %result : !dyn.value",
        dyn_op_module_evaluate = crate::dyn_ops::DynOp::ModuleEvaluate
    );
    if prelink {
        out.push_str(concat!(
            "  ^link_error:\n    %error = ",
            dyn_op_name!(TakeException),
            "\n    %rejected = ",
            dyn_op_name!(AsyncRejected),
            " %error\n    return %rejected : !dyn.value\n"
        ));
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
            "{dyn_op_module_await_location} {}, {}",
            linked.id,
            mlir_str(warning.as_bytes()),
            dyn_op_module_await_location = crate::dyn_ops::DynOp::ModuleAwaitLocation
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
