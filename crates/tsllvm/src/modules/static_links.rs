//! Facts over static ESM dependencies, stopping at CommonJS module records.

use std::ops::Range;

use super::*;

#[derive(Default)]
pub(super) struct StaticLinks {
    members: Vec<ModuleId>,
    components: Vec<Component>,
    component_ids: Vec<usize>,
    pub(super) has_top_level_await: bool,
}

struct Component {
    members: Range<usize>,
    facts: Facts,
}

#[derive(Clone, Copy, Default)]
struct Facts {
    reaches_await: bool,
    reaches_commonjs: bool,
}

impl Facts {
    fn include(&mut self, other: Self) {
        self.reaches_await |= other.reaches_await;
        self.reaches_commonjs |= other.reaches_commonjs;
    }
}

impl StaticLinks {
    pub(super) fn collect(graph: &Graph) -> Self {
        let size = graph.modules.len();
        let mut forward = vec![Vec::new(); size];
        let mut reverse = vec![Vec::new(); size];
        let mut local = vec![Facts::default(); size];
        let mut has_top_level_await = false;
        for id in 0..size {
            if graph.builtin(id) {
                continue;
            }
            if graph.is_commonjs(id) {
                local[id].reaches_commonjs = graph.json_source(id).is_none();
                continue;
            }
            local[id].reaches_await = graph.has_top_level_await(id);
            has_top_level_await |= local[id].reaches_await;
            for dependency in graph.dependencies(id) {
                if graph.is_commonjs(dependency) {
                    local[id].reaches_commonjs |= graph.json_source(dependency).is_none();
                } else {
                    forward[id].push(dependency);
                    reverse[dependency].push(id);
                }
            }
        }

        let mut order = Vec::with_capacity(size);
        let mut seen = vec![false; size];
        for id in 0..size {
            postorder(&forward, id, &mut seen, &mut order);
        }
        seen.fill(false);

        let mut members = Vec::with_capacity(size);
        let mut components = Vec::new();
        let mut component_ids = vec![0; size];
        for id in order.into_iter().rev() {
            if seen[id] {
                continue;
            }
            let start = members.len();
            postorder(&reverse, id, &mut seen, &mut members);
            for &member in &members[start..] {
                component_ids[member] = components.len();
            }
            components.push(Component {
                members: start..members.len(),
                facts: Facts::default(),
            });
        }

        // SCCs are discovered in topological order. Every dependency outside
        // the component has final facts when visited in reverse order.
        for index in (0..components.len()).rev() {
            let mut facts = Facts::default();
            for &member in &members[components[index].members.clone()] {
                facts.include(local[member]);
                for &dependency in &forward[member] {
                    let target = component_ids[dependency];
                    if target != index {
                        facts.include(components[target].facts);
                    }
                }
            }
            components[index].facts = facts;
        }

        Self {
            members,
            components,
            component_ids,
            has_top_level_await,
        }
    }

    fn component(&self, id: ModuleId) -> &Component {
        &self.components[self.component_ids[id]]
    }

    pub(super) fn peers(&self, id: ModuleId) -> impl Iterator<Item = ModuleId> + '_ {
        self.members[self.component(id).members.clone()]
            .iter()
            .copied()
            .filter(move |&peer| peer != id)
    }

    pub(super) fn reaches_await(&self, id: ModuleId) -> bool {
        self.component(id).facts.reaches_await
    }

    pub(super) fn reaches_commonjs(&self, id: ModuleId) -> bool {
        self.component(id).facts.reaches_commonjs
    }
}

fn postorder(
    edges: &[Vec<ModuleId>],
    node: ModuleId,
    seen: &mut [bool],
    order: &mut Vec<ModuleId>,
) {
    if std::mem::replace(&mut seen[node], true) {
        return;
    }
    for &next in &edges[node] {
        postorder(edges, next, seen, order);
    }
    order.push(node);
}
