//! Static imports/exports for the AOT bundler model.
//!
//! Modules flatten into one scope in dependency order. This module owns
//! the name-level rules that keep that honest:
//! - `module_exports`: exported name → canonical local binding.
//! - import execution: alias importer-locals to the already-lowered
//!   target slots (targets always lower first — dependency order).
//! - `default_canonical`: hidden binding for default exports.

use std::collections::{HashMap, HashSet};

use anyhow::{anyhow, Result};
use oxc_ast::ast::{
    Declaration, ExportDefaultDeclarationKind, ImportDeclarationSpecifier,
    ModuleExportName, Program, Statement,
};

use super::{function_name, Gen};
use super::class;

/// Canonical hidden binding for a module's default export.
pub(crate) fn default_canonical(module_idx: usize, is_entry: bool) -> String {
    if is_entry {
        "default".to_string()
    } else {
        format!("default$m{module_idx}")
    }
}

/// Exported name → canonical local binding for one module.
pub(crate) fn module_exports(
    program: &Program<'_>,
    module_idx: usize,
    is_entry: bool,
) -> Result<HashMap<String, String>> {
    let mut out = HashMap::new();
    let mut insert = |exported: String, local: String| {
        out.insert(exported, local);
    };
    for stmt in program.body.iter() {
        match stmt {
            Statement::ExportDeclaration(e) => match &e.declaration {
                Declaration::FunctionDeclaration(f) => {
                    let name = function_name(f)?;
                    insert(name.clone(), name);
                }
                Declaration::ClassDeclaration(c) => {
                    let name = class::class_name(c)?;
                    insert(name.clone(), name);
                }
                Declaration::VariableDeclaration(d) => {
                    for v in d.declarations.iter() {
                        let name = super::binding_name(&v.id);
                        insert(name.clone(), name);
                    }
                }
                Declaration::TSEnumDeclaration(d) => {
                    let name = d.id.name.as_str().to_string();
                    insert(name.clone(), name);
                }
                _ => {}
            },
            Statement::ExportNamedDeclaration(e) => {
                for s in e.specifiers.iter() {
                    insert(export_name(&s.exported)?, export_name(&s.local)?);
                }
            }
            Statement::ExportDefaultDeclaration(e) => {
                let canon = match &e.declaration {
                    ExportDefaultDeclarationKind::FunctionDeclaration(f) => f
                        .id
                        .as_ref()
                        .map_or_else(
                            || default_canonical(module_idx, is_entry),
                            |id| id.name.as_str().to_string(),
                        ),
                    ExportDefaultDeclarationKind::ClassDeclaration(c) => c
                        .id
                        .as_ref()
                        .map_or_else(
                            || {
                                // Anonymous default classes: no binding to alias.
                                String::new()
                            },
                            |id| id.name.as_str().to_string(),
                        ),
                    _ => default_canonical(module_idx, is_entry),
                };
                if canon.is_empty() {
                    anyhow::bail!("anonymous `export default class` unsupported (name it)");
                }
                insert("default".to_string(), canon);
            }
            Statement::ExportAllDeclaration(_)
            | Statement::ExportFromDeclaration(_) => {
                anyhow::bail!("`export *` / `export {{}} from` re-exports planned (not in V0)");
            }
            _ => {}
        }
    }
    Ok(out)
}

/// Module import/export name → string.
pub(crate) fn export_name(name: &ModuleExportName<'_>) -> Result<String> {
    match name {
        ModuleExportName::IdentifierName(id) => Ok(id.name.as_str().to_string()),
        ModuleExportName::IdentifierReference(id) => Ok(id.name.as_str().to_string()),
        ModuleExportName::StringLiteral(s) => Ok(s.value.as_str().to_string()),
    }
}

/// Execute one `import` statement: alias importer-locals to target slots.
/// Targets lower before importers (dependency order), so slots exist.
pub(crate) fn exec_import<'ctx>(
    gen: &mut Gen<'ctx>,
    current_path: &str,
    decl: &oxc_ast::ast::ImportDeclaration<'_>,
) -> Result<()> {
    use oxc_ast::ast::ImportOrExportKind;
    if decl.import_kind == ImportOrExportKind::Type {
        return Ok(()); // `import type` erases fully.
    }
    if decl.phase.is_some() {
        anyhow::bail!("deferred/explicit-resource imports need the async loader (planned)");
    }
    let spec = decl.source.value.as_str();
    let target = gen.import_target(current_path, spec)?;
    let Some(specifiers) = decl.specifiers.as_ref() else {
        return Ok(()); // `import "./side"` — evaluation order covers it.
    };
    for s in specifiers.iter() {
        match s {
            ImportDeclarationSpecifier::ImportSpecifier(s) => {
                if s.import_kind == ImportOrExportKind::Type {
                    continue;
                }
                let remote = export_name(&s.imported)?;
                let local = s.local.name.as_str().to_string();
                alias_binding(gen, &local, &remote, target)?;
            }
            ImportDeclarationSpecifier::ImportDefaultSpecifier(s) => {
                let local = s.local.name.as_str().to_string();
                alias_binding(gen, &local, "default", target)?;
            }
            ImportDeclarationSpecifier::ImportNamespaceSpecifier(s) => {
                anyhow::bail!(
                    "`import * as {}` needs runtime module records (planned)",
                    s.local.name.as_str()
                );
            }
        }
    }
    Ok(())
}

/// Alias an importer-local to an already-lowered target binding.
fn alias_binding(
    gen: &mut Gen<'_>,
    local: &str,
    remote: &str,
    target_idx: usize,
) -> Result<()> {
    let exports = gen.module_exports_cache(target_idx);
    let Some(canon) = exports.get(remote).cloned() else {
        anyhow::bail!("module does not export `{remote}`")
    };
    // Enum aliasing re-keys every member (`import {E}` → local `F`
    // makes `F.A` work). Members are constants — no slots to copy.
    if gen.enums.contains(&canon) {
        let prefix = format!("{canon}.");
        let members: Vec<(String, f64)> = gen
            .enum_consts
            .iter()
            .filter(|(k, _)| k.starts_with(&prefix))
            .map(|(k, v)| (k[prefix.len()..].to_string(), *v))
            .collect();
        gen.enums.insert(local.to_string());
        for (m, v) in members {
            gen.enum_consts.insert(format!("{local}.{m}"), v);
        }
        return Ok(());
    }
    if gen.generators.contains(&canon) {
        anyhow::bail!("generator `{remote}` cannot cross modules in V0 (inline it)");
    }
    // Same-name aliasing (`import {a}`) reuses the defining module's
    // binding — no new claim. Renames (`import {a as b}`) claim locally.
    if local != canon {
        gen.claim(local)?;
    }
    let mut found = false;
    if let Some(slot) = gen.vars.get(&canon).copied() {
        gen.vars.insert(local.to_string(), slot);
        found = true;
    }
    if let Some(fv) = gen.functions.get(&canon).copied() {
        gen.functions.insert(local.to_string(), fv);
        found = true;
    }
    if let Some(ci) = gen.classes.get(&canon).cloned() {
        gen.classes.insert(local.to_string(), ci);
        found = true;
    }
    if !found {
        anyhow::bail!("`{remote}` is not a value binding (types don't cross modules)");
    }
    gen.scope_push_name(local.to_string());
    Ok(())
}
