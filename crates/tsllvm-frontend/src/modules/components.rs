//! Strongly connected components of a module edge projection.

use std::ops::Range;

use super::ModuleId;

#[derive(Default)]
pub(super) struct Components {
    members: Vec<ModuleId>,
    ranges: Vec<Range<usize>>,
    ids: Vec<usize>,
}

impl Components {
    pub(super) fn collect(forward: &[Vec<ModuleId>]) -> Self {
        let size = forward.len();
        let mut reverse = vec![Vec::new(); size];
        for (id, dependencies) in forward.iter().enumerate() {
            for &dependency in dependencies {
                reverse[dependency].push(id);
            }
        }

        let mut order = Vec::with_capacity(size);
        let mut seen = vec![false; size];
        for id in 0..size {
            postorder(forward, id, &mut seen, &mut order);
        }
        seen.fill(false);

        let mut members = Vec::with_capacity(size);
        let mut ranges = Vec::new();
        let mut ids = vec![0; size];
        for id in order.into_iter().rev() {
            if seen[id] {
                continue;
            }
            let start = members.len();
            postorder(&reverse, id, &mut seen, &mut members);
            for &member in &members[start..] {
                ids[member] = ranges.len();
            }
            ranges.push(start..members.len());
        }
        Self {
            members,
            ranges,
            ids,
        }
    }

    pub(super) fn id(&self, module: ModuleId) -> usize {
        self.ids[module]
    }

    pub(super) fn members(&self, component: usize) -> &[ModuleId] {
        &self.members[self.ranges[component].clone()]
    }

    /// Dependents precede dependencies across component boundaries.
    pub(super) fn len(&self) -> usize {
        self.ranges.len()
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
