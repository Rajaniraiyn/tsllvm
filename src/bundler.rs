//! Mini-bundler for static imports (AOT model, no runtime loader).
//!
//! ES modules are resolved at COMPILE time: `import { a } from "./lib"`
//! inlines `lib`'s declarations ahead of entry's statements (evaluation
//! order = dependency order, like the spec). There is no module record
//! at runtime — hence the explicit limits, all diagnosed, never silent:
//!
//! - `import { a }`, `import { a as b }`, `import "./side"`,
//!   `import d from` (+ matching `export` forms): supported.
//! - `import * as ns`: needs runtime module records (planned).
//! - `import()`: needs the async loader (planned after async support).
//! - `export *` / `export {} from`: planned (explicit error for now).
//! - Cycles: rejected (topological evaluation can't order them).
//! - Same top-level name in two modules: rejected (flat-scope honesty;
//!   proper per-module scopes planned).

use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};

use anyhow::{anyhow, Context as _, Result};

/// One loaded module: owned source + canonical path + entry flag.
#[derive(Debug)]
pub struct LoadedModule {
    pub path: String,
    pub source: String,
    pub is_entry: bool,
}

/// Load + topologically order the bundle (dependencies first).
pub fn load_bundle(entry: &str) -> Result<Vec<LoadedModule>> {
    let entry_path = canonical(&PathBuf::from(entry))?;
    let mut order = Vec::new();
    let mut visited = HashSet::new();
    let mut stack = Vec::new();
    visit(&entry_path, &mut order, &mut visited, &mut stack)?;
    // Post-order DFS always finishes the entry last.
    if let Some(last) = order.last_mut() {
        last.is_entry = true;
    }
    Ok(order)
}

fn visit(
    path: &Path,
    order: &mut Vec<LoadedModule>,
    visited: &mut HashSet<PathBuf>,
    stack: &mut Vec<PathBuf>,
) -> Result<()> {
    let canon = canonical(&path.to_path_buf())?;
    if visited.contains(&canon) {
        return Ok(());
    }
    if stack.contains(&canon) {
        let chain = stack
            .iter()
            .map(|p| p.display().to_string())
            .collect::<Vec<_>>()
            .join(" → ");
        anyhow::bail!("circular import: {chain} → {}", canon.display());
    }
    stack.push(canon.clone());
    let source = std::fs::read_to_string(&canon)
        .with_context(|| format!("read {}", canon.display()))?;
    // Discovery parse (throwaway arena): only import/export sources.
    let deps = discovery_sources(&source, &canon.display().to_string());
    for dep in deps {
        let next = resolve(&canon, &dep)?;
        visit(&next, order, visited, stack)?;
    }
    stack.pop();
    visited.insert(canon.clone());
    order.push(LoadedModule {
        path: canon.display().to_string(),
        source,
        is_entry: false,
    });
    Ok(())
}

/// Canonicalize with extension probing (`./x` → `./x.ts` → `./x.js`).
pub(crate) fn canonical(path: &Path) -> Result<PathBuf> {
    if path.is_file() {
        return Ok(path.canonicalize()?);
    }
    for ext in ["ts", "js"] {
        let with_ext = path.with_extension(ext);
        if with_ext.is_file() {
            return Ok(with_ext.canonicalize()?);
        }
        // `with_extension` replaces; also try appending.
        let appended = PathBuf::from(format!("{}.{}", path.display(), ext));
        if appended.is_file() {
            return Ok(appended.canonicalize()?);
        }
    }
    anyhow::bail!(
        "cannot resolve module `{}` (tried .ts/.js extensions)",
        path.display()
    )
}

/// Resolve a source string relative to the importing file.
pub(crate) fn resolve(from: &Path, spec: &str) -> Result<PathBuf> {
    if spec.starts_with('.') {
        let dir = from.parent().unwrap_or_else(|| Path::new("."));
        return Ok(dir.join(spec));
    }
    anyhow::bail!("bare package imports (`{spec}`) need node_modules resolution (planned — use relative paths)");
}

/// Throwaway-parse discovery of static dependency sources.
fn discovery_sources(source: &str, path: &str) -> Vec<String> {
    use oxc_allocator::Allocator;
    use oxc_parser::Parser;
    use oxc_span::SourceType;

    let allocator = Allocator::default();
    let st = SourceType::from_path(path).unwrap_or_else(|_| SourceType::ts());
    let ret = Parser::new(&allocator, source, st).parse();
    let mut deps = Vec::new();
    for stmt in ret.program.body.iter() {
        use oxc_ast::ast::Statement;
        match stmt {
            Statement::ImportDeclaration(d) => {
                deps.push(d.source.value.as_str().to_string());
            }
            Statement::ExportAllDeclaration(d) => {
                deps.push(d.source.value.as_str().to_string());
            }
            Statement::ExportFromDeclaration(d) => {
                deps.push(d.source.value.as_str().to_string());
            }
            _ => {}
        }
    }
    deps
}

/// Module index by canonical path (for import edges).
pub fn index_by_path(modules: &[LoadedModule]) -> HashMap<&str, usize> {
    modules
        .iter()
        .enumerate()
        .map(|(i, m)| (m.path.as_str(), i))
        .collect()
}
