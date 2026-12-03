//! Cycle checks on synchronous require edges into the ESM evaluator.

use super::*;

impl Module<'_, '_> {
    pub(in crate::codegen) fn emit_esm_require_record(
        &self,
        out: &mut String,
        flow: &mut ErrorFlow,
    ) -> Result<()> {
        let linked = self.linked.expect("ESM require record");
        let graph = linked.graph;
        let id = linked.id;
        self.emit_commonjs_record(out, flow);
        cache::emit_load(out, linked, false);
        let mut loader = FnGen::new(self, 0, flow);
        loader.body_id = loader.flow.add_functions(std::iter::once(2));
        let tla = graph.reaches_top_level_await(id);
        let check_cycle = graph.require_needs_cycle_check(id);
        let origin = if check_cycle {
            let origin = loader.require_origin("%parent");
            loader.check_mixed_require_cycle(id, &origin);
            Some(origin)
        } else {
            None
        };
        if (tla || origin.is_some()) && graph.needs_commonjs_prelink(id) {
            let prelink = loader.op(format!("func.call @mod{id}.link_cjs() : () -> !dyn.value"));
            loader.check_module_exception(&prelink, id);
        }
        let evaluation = if tla {
            let filename = graph.filename(id).unwrap_or_default();
            let file = loader.string(filename.as_bytes());
            format!(
                "{dyn_op_common_jsasync_module} %parent, {file}",
                dyn_op_common_jsasync_module = crate::dyn_ops::DynOp::CommonJSAsyncModule
            )
        } else if let Some(origin) = origin {
            format!(
                "{dyn_op_module_require} {id}, false from {origin}",
                dyn_op_module_require = crate::dyn_ops::DynOp::ModuleRequire
            )
        } else {
            format!("func.call @mod{id}.load() : () -> !dyn.value")
        };
        let status = loader.op(evaluation);
        loader.check_module_exception(&status, id);
        let binding = graph.esm_require_value(id, Span::default())?;
        let value = if matches!(binding, crate::modules::LinkedBinding::RequireNamespace(_)) {
            loader.fresh_require_facade(id, Span::default())?
        } else {
            loader.read_module_binding(&binding, Span::default())?
        };
        let record = loader.wrapper_get("module");
        let exports = loader.string(b"exports");
        loader.object_set(&record, &exports, &value);
        let empty = loader.undefined();
        loader.term(format!("return {empty} : !dyn.value"));
        loader.emit_exception_exit();
        FunctionBuilder::dyn_value(&format!("mod{id}.require_esm"))
            .arguments("%wrapper: !dyn.value, %parent: !dyn.value")
            .write(out, &loader.body);
        if graph.require_needs_cycle_check(id) {
            let mut reentry = FnGen::new(self, 0, flow);
            reentry.body_id = reentry.flow.add_functions(std::iter::once(1));
            let origin = reentry.require_origin("%parent");
            let file = graph.filename(id).unwrap_or_default();
            reentry.check_active_esm(id, file, &origin);
            let empty = reentry.undefined();
            reentry.term(format!("return {empty} : !dyn.value"));
            reentry.emit_exception_exit();
            FunctionBuilder::dyn_value(&format!("mod{id}.check_esm_reentry"))
                .arguments("%parent: !dyn.value")
                .write(out, &reentry.body);
        }
        flow.seed(Flow::ModuleException(id), Fact::Error);
        Ok(())
    }
}

impl FnGen<'_, '_, '_> {
    fn require_origin(&mut self, parent: &str) -> String {
        let key = self.string(b"filename");
        self.object_get(parent, &key, Span::default())
    }

    pub(in crate::codegen) fn check_mixed_require_cycle(&mut self, target: usize, origin: &str) {
        let linked = self.m.linked.expect("linked require");
        let graph = linked.graph;
        if !graph.require_needs_cycle_check(target) {
            return;
        }

        let filename = graph.filename(target).unwrap_or_default();
        self.check_active_esm(target, filename, origin);

        let cache = self.op("func.call @cjs.cache.get() : () -> !dyn.value".into());
        for import in graph.commonjs_imports_in_esm(target) {
            let filename = graph.filename(import.id).unwrap_or_default();
            let importer = graph.filename(import.importer).unwrap_or_default();
            let key = self.string(filename.as_bytes());
            let record = self.checked_object_op(format!(
                "{dyn_op_object_get} {cache}, {key}",
                dyn_op_object_get = crate::dyn_ops::DynOp::ObjectGet
            ));
            let executing = self.op(format!(
                "{dyn_op_common_jsexecuting} {record}",
                dyn_op_common_jsexecuting = crate::dyn_ops::DynOp::CommonJSExecuting
            ));
            self.reject_require_cycle(
                &executing,
                &format!(
                    "Cannot import CommonJS Module {} in a cycle. (from {importer})",
                    import.specifier,
                ),
            );
        }
    }

    fn check_active_esm(&mut self, target: usize, filename: &str, importer: &str) {
        let evaluating = self.op(format!(
            "{dyn_op_module_evaluating} {target}",
            dyn_op_module_evaluating = crate::dyn_ops::DynOp::ModuleEvaluating
        ));
        let evaluating = self.truthy(&evaluating);
        let active = self.block();
        let evaluate = self.block();
        self.term(format!("cf.cond_br {evaluating}, {active}, {evaluate}"));
        self.start(&active);
        let origin = self.op(format!(
            "{dyn_op_module_require_origin} {target}",
            dyn_op_module_require_origin = crate::dyn_ops::DynOp::ModuleRequireOrigin
        ));
        let prefix = format!("Cannot require() ES Module {filename} in a cycle. (from ");
        let prefix = self.string(prefix.as_bytes());
        let previously_required = self.truthy(&origin);
        let cached = self.block();
        let first = self.block();
        self.term(format!(
            "cf.cond_br {previously_required}, {cached}, {first}"
        ));
        self.start(&cached);
        let message = self.binary(BinOp::Addition, &prefix, &origin);
        let suffix = self.string(b")");
        let message = self.binary(BinOp::Addition, &message, &suffix);
        self.checked_object_op(format!(
            "{dyn_op_common_jscycle} {message}",
            dyn_op_common_jscycle = crate::dyn_ops::DynOp::CommonJSCycle
        ));
        self.jump(&evaluate);

        self.start(&first);
        let message = self.binary(BinOp::Addition, &prefix, importer);
        let extra = self.string(
            b") A cycle involving require(esm) is not allowed to maintain invariants \
              mandated by the ECMAScript specification. Try making at least part \
              of the dependency in the graph lazily loaded.",
        );
        let message = self.binary(BinOp::Addition, &message, &extra);
        self.checked_object_op(format!(
            "{dyn_op_common_jscycle} {message}",
            dyn_op_common_jscycle = crate::dyn_ops::DynOp::CommonJSCycle
        ));
        self.start(&evaluate);
    }

    fn reject_require_cycle(&mut self, active: &str, message: &str) {
        let active = self.truthy(active);
        let cycle = self.block();
        let evaluate = self.block();
        self.term(format!("cf.cond_br {active}, {cycle}, {evaluate}"));
        self.start(&cycle);
        let message = self.string(message.as_bytes());
        self.checked_object_op(format!(
            "{dyn_op_common_jscycle} {message}",
            dyn_op_common_jscycle = crate::dyn_ops::DynOp::CommonJSCycle
        ));
        self.start(&evaluate);
    }
}
