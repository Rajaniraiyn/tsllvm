//! Cycle facts over static imports and resolved require edges.

use super::{components::Components, *};

#[derive(Default)]
pub(super) struct RequireCycles {
    esm_targets: HashSet<ModuleId>,
    commonjs_exports: bool,
}

impl Graph<'_> {
    pub(super) fn find_require_cycles(&self) -> RequireCycles {
        let mut cycles = RequireCycles::default();
        let observable = self.commonjs_loader_observable();
        let mut requires = Vec::new();
        let mut needs_components = false;
        for (id, module) in self.modules.iter().enumerate() {
            let Module::Source(source) = module else {
                continue;
            };
            for (name, target) in source
                .record
                .requires
                .values()
                .flat_map(|request| &request.targets)
            {
                let Some(&target) = target.target() else {
                    continue;
                };
                if self.builtin(target) {
                    cycles.commonjs_exports |= observable && !name.starts_with("node:");
                    continue;
                }
                let commonjs = self.is_commonjs(target);
                cycles.commonjs_exports |= observable && commonjs;
                needs_components |= !observable || !commonjs;
                requires.push((id, target));
            }
        }
        if !needs_components {
            return cycles;
        }

        let mut forward = vec![Vec::new(); self.modules.len()];
        for (id, dependencies) in forward.iter_mut().enumerate() {
            if !self.builtin(id) {
                dependencies.extend(self.dependencies(id));
            }
        }
        for &(importer, target) in &requires {
            forward[importer].push(target);
        }
        let components = Components::collect(&forward);
        for (importer, target) in requires {
            // The require edge already goes from importer to target. Sharing
            // a component proves there is also a path back to the importer.
            if components.id(importer) == components.id(target) {
                if self.is_commonjs(target) {
                    cycles.commonjs_exports = true;
                } else {
                    cycles.esm_targets.insert(target);
                }
            }
        }
        cycles
    }

    pub(crate) fn has_mixed_require_cycles(&self) -> bool {
        !self.require_cycles.esm_targets.is_empty()
    }

    pub(crate) fn require_needs_cycle_check(&self, target: ModuleId) -> bool {
        self.require_cycles.esm_targets.contains(&target)
    }

    pub(crate) fn uses_commonjs_circular_exports(&self) -> bool {
        self.require_cycles.commonjs_exports
    }
}
