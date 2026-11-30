//! Cycle checks on synchronous require edges into the ESM evaluator.

use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn check_mixed_require_cycle(&mut self, target: usize) {
        let linked = self.m.linked.expect("linked require");
        let graph = linked.graph;
        if !graph.require_needs_cycle_check(target) {
            return;
        }

        let filename = graph.metadata(target, "filename").unwrap_or_default();
        let importer = graph.metadata(linked.id, "filename").unwrap_or_default();
        self.check_active_esm(target, filename, importer);

        let cache = self.op("func.call @cjs.cache.get() : () -> !dyn.value".into());
        for import in graph.commonjs_imports_in_esm(target) {
            let filename = graph.metadata(import.id, "filename").unwrap_or_default();
            let importer = graph
                .metadata(import.importer, "filename")
                .unwrap_or_default();
            let key = self.string(filename.as_bytes());
            let record = self.checked_object_op(format!("dyn.object.get {cache}, {key}"));
            let executing = self.op(format!("dyn.cjs.executing {record}"));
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
        let evaluating = self.op(format!("dyn.module.evaluating {target}"));
        let evaluating = self.truthy(&evaluating);
        let active = self.block();
        let evaluate = self.block();
        self.term(format!("cf.cond_br {evaluating}, {active}, {evaluate}"));
        self.start(&active);
        let origin = self.op(format!("dyn.module.require_origin {target}"));
        let previously_required = self.truthy(&origin);
        let cached = self.block();
        let first = self.block();
        self.term(format!(
            "cf.cond_br {previously_required}, {cached}, {first}"
        ));
        self.start(&cached);
        let prefix = format!("Cannot require() ES Module {filename} in a cycle. (from ");
        let prefix = self.string(prefix.as_bytes());
        let message = self.binary("add", &prefix, &origin);
        let suffix = self.string(b")");
        let message = self.binary("add", &message, &suffix);
        self.checked_object_op(format!("dyn.cjs.cycle {message}"));
        self.jump(&evaluate);

        self.start(&first);
        let message = format!(
            "Cannot require() ES Module {filename} in a cycle. (from {importer}) \
             A cycle involving require(esm) is not allowed to maintain invariants \
             mandated by the ECMAScript specification. Try making at least part \
             of the dependency in the graph lazily loaded."
        );
        let message = self.string(message.as_bytes());
        self.checked_object_op(format!("dyn.cjs.cycle {message}"));
        self.start(&evaluate);
    }

    fn reject_require_cycle(&mut self, active: &str, message: &str) {
        let active = self.truthy(active);
        let cycle = self.block();
        let evaluate = self.block();
        self.term(format!("cf.cond_br {active}, {cycle}, {evaluate}"));
        self.start(&cycle);
        let message = self.string(message.as_bytes());
        self.checked_object_op(format!("dyn.cjs.cycle {message}"));
        self.start(&evaluate);
    }
}
