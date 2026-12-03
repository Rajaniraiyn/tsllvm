//! Closed-world import dispatch. Resolution uses the graph, while evaluation
//! enters the existing cached module loaders from the host job queue.
use super::*;

impl FnGen<'_, '_, '_> {
    pub(in crate::codegen) fn dynamic_import(
        &mut self,
        node: &ImportExpression<'_>,
    ) -> Result<String> {
        let Some(linked) = self.m.linked else {
            return unsupported(
                node.span,
                "dynamic import() requires a disk-backed entry point",
            );
        };
        let graph = linked.graph;
        let targets = graph.dynamic_targets(linked.id, node.span);
        for (_, id) in targets {
            if graph.builtin(*id) && !graph.builtin_descriptor(*id).has_default {
                return unsupported(
                    node.span,
                    &format!("namespace of {}", graph.builtin_descriptor(*id).name),
                );
            }
        }
        let source = self.expr(&node.source)?;
        let specifier = self.op(format!(
            "{dyn_op_import_string} {source}",
            dyn_op_import_string = crate::dyn_ops::DynOp::ImportString
        ));
        let failed = self.op(format!(
            "{dyn_op_is_exception} {specifier}",
            dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
        ));
        let error = self.block();
        let dispatch = self.block();
        let done = self.block();
        self.term(format!("cf.cond_br {failed}, {error}, {dispatch}"));
        self.start(&error);
        let exception = self.op(dyn_op_name!(TakeException).into());
        let rejected = self.op(format!(
            "{dyn_op_async_rejected} {exception}",
            dyn_op_async_rejected = crate::dyn_ops::DynOp::AsyncRejected
        ));
        self.term(format!("cf.br {done}({rejected} : !dyn.value)"));

        self.start(&dispatch);
        for (name, id) in targets {
            let matched = self.block();
            let next = self.block();
            let expected = self.string(name.as_bytes());
            let same = self.binary(BinOp::StrictEquality, &specifier, &expected);
            let same = self.truthy(&same);
            self.term(format!("cf.cond_br {same}, {matched}, {next}"));
            self.start(&matched);
            let namespace = namespaces::Namespace {
                id: *id,
                require_facade: false,
            };
            self.flow.namespaces.insert(namespace);
            let getter = format!("@{}.get", namespace.symbol());
            let promise = if graph.builtin(*id) {
                let initialized = self.op(graph.builtin_descriptor(*id).link());
                self.op(format!(
                    "{dyn_op_import_builtin} {getter}, {initialized}",
                    dyn_op_import_builtin = crate::dyn_ops::DynOp::ImportBuiltin
                ))
            } else if graph.uses_module_evaluation_table() && !graph.is_commonjs(*id) {
                let depth = graph.dynamic_dependency_depth(*id);
                self.op(format!(
                    "{dyn_op_module_import} {id}, @mod{id}.evaluate, {getter}, {depth}",
                    dyn_op_module_import = crate::dyn_ops::DynOp::ModuleImport
                ))
            } else {
                let (loader, status) = if graph.is_commonjs(*id) {
                    ("import", "imported")
                } else {
                    ("load", "started")
                };
                let loaded = self.op(format!(
                    "{dyn_op_global_ref} @mod{id}.{status}",
                    dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef
                ));
                let depth = graph.dynamic_dependency_depth(*id);
                self.op(format!(
                    "{dyn_op_import_module} @mod{id}.{loader}, {getter}, {loaded}, {depth}",
                    dyn_op_import_module = crate::dyn_ops::DynOp::ImportModule
                ))
            };
            self.term(format!("cf.br {done}({promise} : !dyn.value)"));
            self.start(&next);
        }
        let importer = self.string(graph.filename(linked.id).unwrap_or("").as_bytes());
        let rejected = self.op(format!(
            "{dyn_op_import_missing} {specifier}, {importer}",
            dyn_op_import_missing = crate::dyn_ops::DynOp::ImportMissing
        ));
        self.term(format!("cf.br {done}({rejected} : !dyn.value)"));
        let promise = self.val();
        self.start(&format!("{done}({promise}: !dyn.value)"));
        Ok(promise)
    }
}
