//! Emit a linked module graph: each source module, then the shared
//! instantiation, evaluation and entry driver.

use super::*;
use crate::modules::{Graph, Linked, ModuleId};

mod async_modules;
mod builtin_modules;
mod c_exports;
pub(super) mod commonjs;
mod dynamic_import;
pub(super) mod modules;
pub(super) mod namespaces;
pub(super) mod symbols;

type Errors<T> = std::result::Result<T, Vec<String>>;

pub(crate) fn emit_graph(graph: &Graph<'_>, test262_host: bool) -> Errors<String> {
    if graph.is_standalone_commonjs() {
        let (program, scoping) = graph.syntax(0);
        let path = graph.source_path(0);
        let options = EmitOptions {
            hints: hints(graph, 0),
            path,
            test262_host,
            commonjs_path: Some(path),
            entry_path: Some(path),
        };
        return emit_module(program, scoping, options)
            .map_err(|e| graph.error(0, e.span, &e.message));
    }
    emit_with_stack_sites(
        graph,
        |emitter, out, order| emitter.finish(out, graph, order),
        test262_host,
    )
}

/// Emits the graph, then emits it again with logical stack sites when it may
/// print a built-in Error: the printed stack text needs them, and programs
/// that never print one keep the cheaper lowering.
fn emit_with_stack_sites(
    graph: &Graph<'_>,
    mut finish: impl FnMut(
        GraphEmitter,
        &mut String,
        &[ModuleId],
    ) -> std::result::Result<bool, (ModuleId, CompileError)>,
    test262_host: bool,
) -> Errors<String> {
    let observes_stack = graph_observes_stack(graph);
    for tracks_stack_sites in [observes_stack, true] {
        let mut out = String::new();
        let (emitter, order) = emit_modules(graph, &mut out, test262_host, tracks_stack_sites)?;
        let prints_errors = finish(emitter, &mut out, &order)
            .map_err(|(id, e)| graph.error(id, e.span, &e.message))?;
        if tracks_stack_sites || !prints_errors {
            return Ok(out);
        }
    }
    unreachable!("a graph emitted with stack sites needs no second emission")
}

fn graph_observes_stack(graph: &Graph<'_>) -> bool {
    (0..graph.module_count())
        .filter(|&id| !graph.builtin(id))
        .any(|id| stack_sites::may_observe(graph.syntax(id).0))
}

/// MLIR and the matching C header for a library entry's exports.
pub(crate) fn emit_library(graph: &Graph<'_>) -> Errors<(String, String)> {
    let exports = graph.c_exports()?;
    let exports = c_exports::CExports::collect(graph.syntax(0).0, exports.into_iter())
        .map_err(|e| graph.error(0, e.span, &e.message))?;
    let mut header = String::new();
    let mlir = emit_with_stack_sites(
        graph,
        |emitter, mlir, order| {
            if emitter.drives_dispatcher(graph) {
                return Err((
                    0,
                    CompileError {
                        span: Span::default(),
                        message:
                            "C libraries do not support code that requires the Node dispatcher"
                                .into(),
                    },
                ));
            }
            header.clear();
            exports.emit(mlir, &mut header);
            emitter.finish(mlir, graph, order)
        },
        false,
    )?;
    Ok((mlir, header))
}

fn hints(graph: &Graph<'_>, id: ModuleId) -> Hints {
    let (program, scoping) = graph.syntax(id);
    Hints::for_file(
        graph.source_path(id),
        graph.source_text(id),
        program,
        scoping,
    )
}

fn emit_modules(
    graph: &Graph<'_>,
    out: &mut String,
    test262_host: bool,
    tracks_stack_sites: bool,
) -> Errors<(GraphEmitter, Vec<ModuleId>)> {
    let order: Vec<_> = (0..graph.module_count())
        .filter(|&id| !graph.builtin(id))
        .collect();
    let linked = order
        .iter()
        .map(|&id| graph.link(id))
        .collect::<Errors<Vec<_>>>()?;
    let mut emitter = GraphEmitter::new(test262_host, tracks_stack_sites);
    for linked in &linked {
        let id = linked.id;
        let (program, scoping) = graph.syntax(id);
        let emitted = emitter
            .emit(
                program,
                scoping,
                if graph.is_script(id) {
                    Hints::Off
                } else {
                    hints(graph, id)
                },
                linked,
                graph.source_path(id),
            )
            .map_err(|e| graph.error(id, e.span, &e.message))?;
        out.push_str(&emitted);
    }
    Ok((emitter, order))
}

pub(crate) struct GraphEmitter {
    flow: ErrorFlow,
    drives_dispatcher: bool,
    test262_host: bool,
    tracks_stack_sites: bool,
}

impl GraphEmitter {
    fn new(test262_host: bool, tracks_stack_sites: bool) -> Self {
        Self {
            flow: ErrorFlow::new(Vec::new()),
            drives_dispatcher: false,
            test262_host,
            tracks_stack_sites,
        }
    }

    pub(crate) fn emit<'a>(
        &mut self,
        program: &'a Program<'a>,
        scoping: &Scoping,
        hints: Hints,
        linked: &Linked<'_>,
        path: &Path,
    ) -> Result<String> {
        let legacy = annex_b::prepare(program, scoping);
        let locations = Locations::new(path, program.source_text);
        let mut module = closures::analyze(
            program,
            scoping,
            Some(linked),
            legacy.as_ref(),
            locations,
            self.tracks_stack_sites,
        )?;
        module.hints = hints;
        module.test262_host = self.test262_host;
        module.test262_script_globals = self.test262_host && module.uses_test262_eval(program);
        module.throw_display_path = Some(if linked.graph.is_module(linked.id) {
            linked.graph.url(linked.id).to_owned()
        } else {
            path.display().to_string()
        });
        self.drives_dispatcher |= module.has_dynamic_constructor
            || module.has_eval
            || async_functions::needs_dispatcher(program, scoping);
        self.flow.module = linked.id;
        module.function_base = self.flow.add_functions(module.arities().chain([0, 0]));
        module.emit_linked(program, &mut self.flow)
    }

    pub(crate) fn drives_dispatcher(&self, graph: &Graph) -> bool {
        self.drives_dispatcher
            || graph.uses_dispatcher_builtin()
            || graph.uses_module_evaluation_table()
            || graph.uses_commonjs_circular_exports()
    }

    pub(crate) fn finish(
        mut self,
        out: &mut String,
        graph: &Graph,
        order: &[ModuleId],
    ) -> std::result::Result<bool, (ModuleId, CompileError)> {
        let async_modules = graph.uses_module_evaluation_table();
        self.drives_dispatcher = self.drives_dispatcher(graph);
        commonjs::emit_module_prototype(out, graph, order, &mut self.flow);
        commonjs::prelink::emit(out, graph, order);
        namespaces::emit_namespaces(out, graph, &mut self.flow);
        out.push_str(&self.flow.dynamic_functions);
        self.flow.regexps.emit(out);
        let mut entry = String::new();
        FunctionBuilder::new("tsjs_main").begin(&mut entry);
        if self.drives_dispatcher {
            entry.push_str(concat!("    ", dyn_op_name!(AsyncInstall), "\n"));
            process::emit_entry(&mut entry, graph.entry_path());
        }
        if self.test262_host {
            test262::emit_host_start(&mut entry, &self.flow);
        }
        let prints_errors = self.flow.validate()?;
        for &id in order {
            let _ = writeln!(entry, "    func.call @mod{id}.init() : () -> ()");
        }
        if async_modules {
            async_modules::register(&mut entry, graph, order);
            if graph.is_module(0) {
                let prelink = graph.needs_commonjs_prelink(0);
                if prelink {
                    commonjs::prelink::emit_gate(&mut entry, 0, "^link_error", "^linked");
                }
                entry.push_str(concat!(
                    "    ",
                    dyn_op_name!(ModuleEntry),
                    " 0\n    ",
                    dyn_op_name!(AsyncDrain),
                    " true\n"
                ));
                FunctionBuilder::return_void(&mut entry);
                if prelink {
                    entry.push_str(concat!(
                        "  ^link_error:\n    ",
                        dyn_op_name!(ReportException),
                        " {esm_startup}\n"
                    ));
                }
                FunctionBuilder::end(&mut entry, None);
                Location::Named("module entry").template(out, &entry);
                return Ok(prints_errors);
            }
        }
        let body = if graph.is_script(0) { "eval" } else { "load" };
        let _ = writeln!(
            entry,
            "    %result = func.call @mod0.{body}() : () -> !dyn.value"
        );
        entry.push_str(concat!(
            "    %failed = ",
            dyn_op_name!(IsException),
            " %result\n\
             \x20   cf.cond_br %failed, ^error, ^done\n\
             \x20 ^done:\n"
        ));
        if self.drives_dispatcher {
            let _ = writeln!(
                entry,
                "    {dyn_op_async_drain} {}",
                graph.is_module(0),
                dyn_op_async_drain = crate::dyn_ops::DynOp::AsyncDrain
            );
        }
        FunctionBuilder::return_void(&mut entry);
        entry.push_str(concat!("  ^error:\n    ", dyn_op_name!(ReportException)));
        if graph.is_module(0) {
            entry.push_str(" {esm_startup}");
        }
        entry.push('\n');
        FunctionBuilder::end(&mut entry, None);
        Location::Named("module entry").template(out, &entry);
        Ok(prints_errors)
    }
}
