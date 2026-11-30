//! Native module evaluation descriptors and top-level suspension.
use oxc_ast_visit::{Visit, walk};
use oxc_syntax::scope::ScopeFlags;

use super::*;
use crate::modules::{Graph, ModuleId};

pub(crate) fn has_top_level_await(program: &Program<'_>) -> bool {
    #[derive(Default)]
    struct TopLevelAwait(bool);

    impl<'a> Visit<'a> for TopLevelAwait {
        fn visit_function(&mut self, _: &Function<'a>, _: ScopeFlags) {}

        fn visit_arrow_function_expression(&mut self, _: &ArrowFunctionExpression<'a>) {}

        fn visit_await_expression(&mut self, _: &AwaitExpression<'a>) {
            self.0 = true;
        }

        fn visit_for_of_statement(&mut self, node: &ForOfStatement<'a>) {
            self.0 |= node.r#await;
            walk::walk_for_of_statement(self, node);
        }
    }

    let mut visitor = TopLevelAwait::default();
    visitor.visit_program(program);
    visitor.0
}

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
    let _ = writeln!(out, "func.func @mod{id}.prepare() -> !dyn.value {{");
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
    out.push_str("}\n");
    if graph.is_commonjs(id) {
        return;
    }
    let prelink = !graph.commonjs_links(id).is_empty();
    let _ = writeln!(out, "func.func @mod{id}.load() -> !dyn.value {{");
    if prelink {
        commonjs_prelink::emit_gate(out, id, "^link_error", "^linked");
    }
    let _ = writeln!(
        out,
        "    %result = dyn.module.require {id}, {}\n    return %result : !dyn.value",
        graph.reaches_top_level_await(id)
    );
    if prelink {
        out.push_str("  ^link_error:\n    return %linkedCjs : !dyn.value\n");
    }
    out.push_str("}\n");
    let _ = writeln!(out, "func.func @mod{id}.evaluate() -> !dyn.value {{");
    if prelink {
        commonjs_prelink::emit_gate(out, id, "^link_error", "^linked");
    }
    let _ = writeln!(
        out,
        "    %result = dyn.module.evaluate {id}\n    return %result : !dyn.value"
    );
    if prelink {
        out.push_str("  ^link_error:\n    %error = dyn.take_exception\n    %rejected = dyn.async.rejected %error\n    return %rejected : !dyn.value\n");
    }
    out.push_str("}\n");
}

impl FnGen<'_, '_, '_> {
    pub(super) fn module_await_location(&mut self, span: Span) {
        if !self.m.async_module_body(self.idx) {
            return;
        }
        let linked = self.m.linked.expect("async module");
        let url = linked.graph.metadata(linked.id, "url").expect("module URL");
        let offset = span.start as usize;
        let (line, column) = linked.graph.source_location(linked.id, offset);
        let start = offset + 1 - column;
        let source = self.m.source[start..]
            .split(['\r', '\n', '\u{2028}', '\u{2029}'])
            .next()
            .unwrap();
        let mut caret = String::new();
        for unit in self.m.source[start..offset].encode_utf16() {
            caret.push(if unit == u16::from(b'\t') { '\t' } else { ' ' });
        }
        let warning = format!(
            "Warning: Detected unsettled top-level await at {url}:{line}\n{source}\n{caret}^\n\n\n\n"
        );
        self.line(format!(
            "dyn.module.await_location {}, {}",
            linked.id,
            mlir_str(warning.as_bytes())
        ));
    }

    pub(super) fn allows_await(&self) -> bool {
        self.m.fns[self.idx].is_async() || self.m.async_module_body(self.idx)
    }
}

impl Module<'_, '_> {
    pub(super) fn async_module_body(&self, idx: usize) -> bool {
        idx == 0
            && self
                .linked
                .is_some_and(|linked| linked.graph.has_top_level_await(linked.id))
    }
}
