//! Mixed cycles keep distinct import and require edges. The graph identifies
//! where the runtime evaluator needs to distinguish cycle reentry.

use super::*;

pub(crate) struct CommonJSImport<'a> {
    pub id: ModuleId,
    pub importer: ModuleId,
    pub specifier: &'a str,
}

impl Graph {
    pub(super) fn commonjs_reexports(
        &self,
        id: ModuleId,
    ) -> impl DoubleEndedIterator<Item = ModuleId> + '_ {
        let record = &self.source(id).record;
        record.commonjs_exports.reexports.iter().filter_map(|span| {
            let request = record.requires.get(&(span.start, span.end))?;
            let [(_, target)] = request.targets.as_slice() else {
                return None;
            };
            target
                .target()
                .copied()
                .filter(|&id| self.is_commonjs(id) && self.json_source(id).is_none())
        })
    }

    pub(crate) fn needs_commonjs_prelink(&self, id: ModuleId) -> bool {
        self.commonjs_loader_observable() && self.static_links.reaches_commonjs(id)
    }

    pub(crate) fn commonjs_prelink_targets(&self, root: ModuleId) -> Vec<ModuleId> {
        let mut links = Vec::new();
        if !self.needs_commonjs_prelink(root) {
            return links;
        }
        // Visit in source order so cache writes and their errors stay observable
        // in the same order. SCC facts only prune branches with no records.
        let mut visited = HashSet::new();
        let mut pending = vec![root];
        while let Some(id) = pending.pop() {
            if !self.static_links.reaches_commonjs(id) || !visited.insert(id) {
                continue;
            }
            if self.is_commonjs(id) {
                links.push(id);
                pending.extend(self.commonjs_reexports(id).rev());
            } else {
                let start = pending.len();
                pending.extend(self.dependencies(id));
                pending[start..].reverse();
            }
        }
        links
    }

    pub(super) fn requires_async_esm(&self) -> bool {
        if !self.uses_async_module_evaluation() {
            return false;
        }
        self.modules.iter().any(|module| {
            let Module::Source(source) = module else {
                return false;
            };
            source
                .record
                .requires
                .values()
                .flat_map(|request| &request.targets)
                .filter_map(|(_, target)| target.target().copied())
                .any(|target| self.reaches_top_level_await(target))
        })
    }

    pub(super) fn observable_esm_require_records(&self) -> HashSet<ModuleId> {
        if !self.commonjs_loader_observable() {
            return HashSet::new();
        }
        self.modules
            .iter()
            .filter_map(|module| match module {
                Module::Source(source) => Some(&source.record.requires),
                Module::Builtin(_) => None,
            })
            .flat_map(|requires| requires.values().flat_map(|request| &request.targets))
            .filter_map(|(_, target)| target.target().copied())
            .filter(|&target| !self.builtin(target) && !self.is_commonjs(target))
            .collect()
    }

    pub(crate) fn has_esm_require_record(&self, id: ModuleId) -> bool {
        self.esm_require_records.contains(&id)
    }

    pub(super) fn resolve_require_filename(
        &self,
        id: ModuleId,
        specifier: &str,
        span: Span,
    ) -> Result<RequireResolution<String>, Vec<String>> {
        match self.resolution.require(&self.source(id).file, specifier) {
            Ok(RequireResolution::Found(target)) => Ok(RequireResolution::Found(match target {
                Target::Builtin(_) => specifier.to_owned(),
                Target::File(file) => file.path.to_string_lossy().into_owned(),
            })),
            Ok(RequireResolution::Missing) => Ok(RequireResolution::Missing),
            Ok(RequireResolution::PackageError { code, message }) => {
                Ok(RequireResolution::PackageError { code, message })
            }
            Err(error) => {
                Err(self.error(id, span, &format!("cannot resolve {specifier:?}: {error}")))
            }
        }
    }

    pub(crate) fn require_resolutions(
        &self,
        id: ModuleId,
    ) -> impl Iterator<Item = (&str, &RequireResolution<String>)> {
        self.source(id)
            .record
            .require_resolutions
            .iter()
            .map(|(name, path)| (name.as_str(), path))
    }

    pub(super) fn find_mixed_require_targets(&self) -> HashSet<ModuleId> {
        let mut targets = HashSet::new();
        for (id, module) in self.modules.iter().enumerate() {
            let Module::Source(source) = module else {
                continue;
            };
            for (_, target) in source
                .record
                .requires
                .values()
                .flat_map(|request| &request.targets)
            {
                if let Some(target) = target.target()
                    && !self.is_commonjs(*target)
                    && self.reaches(*target, id, &mut HashSet::new())
                {
                    targets.insert(*target);
                }
            }
        }
        targets
    }

    pub(crate) fn has_mixed_require_cycles(&self) -> bool {
        !self.mixed_require_targets.is_empty()
    }

    pub(crate) fn require_needs_cycle_check(&self, target: ModuleId) -> bool {
        self.mixed_require_targets.contains(&target)
    }

    fn find_commonjs_snapshot_targets(&self) -> HashSet<ModuleId> {
        let mut targets = HashSet::new();
        for module in &self.modules {
            let Module::Source(source) = module else {
                continue;
            };
            let record = &source.record;
            let static_imports = record.dependencies.iter().map(|dep| dep.id);
            let dynamic_imports = record.dynamic_imports.values().flatten().map(|(_, id)| *id);
            targets.extend(
                static_imports
                    .chain(dynamic_imports)
                    .filter(|&id| self.is_commonjs(id)),
            );
        }
        targets
    }

    pub(crate) fn commonjs_needs_export_snapshot(&self, id: ModuleId) -> bool {
        self.commonjs_snapshot_targets
            .get_or_init(|| self.find_commonjs_snapshot_targets())
            .contains(&id)
    }

    pub(crate) fn commonjs_imports_in_esm(&self, root: ModuleId) -> Vec<CommonJSImport<'_>> {
        fn collect<'a>(
            graph: &'a Graph,
            id: ModuleId,
            visited: &mut HashSet<ModuleId>,
            imports: &mut Vec<CommonJSImport<'a>>,
        ) {
            if graph.builtin(id) || !visited.insert(id) {
                return;
            }
            for dependency in &graph.source(id).record.dependencies {
                if graph.is_commonjs(dependency.id) {
                    imports.push(CommonJSImport {
                        id: dependency.id,
                        importer: id,
                        specifier: &dependency.specifier,
                    });
                } else {
                    collect(graph, dependency.id, visited, imports);
                }
            }
        }
        let mut imports = Vec::new();
        collect(self, root, &mut HashSet::new(), &mut imports);
        imports
    }
}
