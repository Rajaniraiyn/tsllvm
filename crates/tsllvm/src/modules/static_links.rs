//! Facts over static ESM dependencies, stopping at CommonJS module records.

use super::{components::Components, *};

#[derive(Default)]
pub(super) struct StaticLinks {
    components: Components,
    facts: Vec<Facts>,
    pub(super) has_top_level_await: bool,
}

#[derive(Clone, Copy, Default)]
struct Facts {
    reaches_await: bool,
    reaches_builtin: bool,
    reaches_commonjs: bool,
}

impl Facts {
    fn include(&mut self, other: Self) {
        self.reaches_await |= other.reaches_await;
        self.reaches_builtin |= other.reaches_builtin;
        self.reaches_commonjs |= other.reaches_commonjs;
    }
}

impl StaticLinks {
    pub(super) fn collect(graph: &Graph) -> Self {
        let size = graph.modules.len();
        let mut forward = vec![Vec::new(); size];
        let mut local = vec![Facts::default(); size];
        let mut has_top_level_await = false;
        for id in 0..size {
            if graph.builtin(id) {
                local[id].reaches_builtin = true;
                continue;
            }
            if graph.is_commonjs(id) {
                local[id].reaches_commonjs = graph.json_source(id).is_none();
                continue;
            }
            local[id].reaches_await = graph.has_top_level_await(id);
            has_top_level_await |= local[id].reaches_await;
            for dependency in graph.static_dependencies(id) {
                if graph.builtin(dependency) {
                    local[id].reaches_builtin = true;
                } else if graph.is_commonjs(dependency) {
                    local[id].reaches_commonjs |= graph.json_source(dependency).is_none();
                } else {
                    forward[id].push(dependency);
                }
            }
        }

        let components = Components::collect(&forward);
        let mut summaries = vec![Facts::default(); components.len()];

        // SCCs are discovered in topological order. Every dependency outside
        // the component has final facts when visited in reverse order.
        for index in (0..components.len()).rev() {
            let mut facts = Facts::default();
            for &member in components.members(index) {
                facts.include(local[member]);
                for &dependency in &forward[member] {
                    let target = components.id(dependency);
                    if target != index {
                        facts.include(summaries[target]);
                    }
                }
            }
            summaries[index] = facts;
        }

        Self {
            components,
            facts: summaries,
            has_top_level_await,
        }
    }

    pub(super) fn peers(&self, id: ModuleId) -> impl Iterator<Item = ModuleId> + '_ {
        self.components
            .members(self.components.id(id))
            .iter()
            .copied()
            .filter(move |&peer| peer != id)
    }

    pub(super) fn reaches_await(&self, id: ModuleId) -> bool {
        self.facts[self.components.id(id)].reaches_await
    }

    pub(super) fn reaches_builtin(&self, id: ModuleId) -> bool {
        self.facts[self.components.id(id)].reaches_builtin
    }

    pub(super) fn reaches_commonjs(&self, id: ModuleId) -> bool {
        self.facts[self.components.id(id)].reaches_commonjs
    }
}
