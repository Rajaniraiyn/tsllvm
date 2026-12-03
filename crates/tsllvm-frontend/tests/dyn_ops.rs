use std::collections::BTreeSet;
use std::fs;
use std::path::{Path, PathBuf};

// DynDialect registers the op list generated from DynOps.td and its includes.
fn registered_ops(dialect: &Path) -> BTreeSet<String> {
    let mut pending = vec![dialect.join("DynOps.td")];
    let mut visited = BTreeSet::new();
    let mut ops = BTreeSet::new();

    while let Some(path) = pending.pop() {
        if !visited.insert(path.clone()) {
            continue;
        }
        let source = fs::read_to_string(&path)
            .unwrap_or_else(|error| panic!("reading {}: {error}", path.display()));
        for line in source.lines().map(str::trim) {
            if let Some(include) = line
                .strip_prefix("include \"tsllvm/Dialect/Dyn/")
                .and_then(|line| line.strip_suffix('"'))
            {
                pending.push(dialect.join(include));
            }
            let Some((record, base)) = line
                .strip_prefix("def Dyn_")
                .and_then(|line| line.split_once(':'))
            else {
                continue;
            };
            if !record.trim_end().ends_with("Op") {
                continue;
            }
            let mnemonic = base
                .split_once("<\"")
                .and_then(|(_, arguments)| arguments.split_once('"'))
                .map(|(name, _)| name)
                .unwrap_or_else(|| panic!("missing mnemonic for {record} in {}", path.display()));
            ops.insert(mnemonic.to_owned());
        }
    }
    ops
}

fn rust_sources(root: &Path) -> Vec<PathBuf> {
    let mut pending = vec![root.to_owned()];
    let mut sources = Vec::new();
    while let Some(dir) = pending.pop() {
        for item in fs::read_dir(dir).unwrap() {
            let item = item.unwrap();
            if item.file_type().unwrap().is_dir() {
                pending.push(item.path());
            } else if item.path().extension().is_some_and(|ext| ext == "rs") {
                sources.push(item.path());
            }
        }
    }
    sources
}

#[test]
fn emitted_dyn_ops_are_registered() {
    let frontend = Path::new(env!("CARGO_MANIFEST_DIR"));
    let dialect = frontend.join("../tsllvm-backend/cpp/include/tsllvm/Dialect/Dyn");
    let registered = registered_ops(&dialect);
    let mut emitted = BTreeSet::new();
    let mut errors = BTreeSet::new();

    for path in rust_sources(&frontend.join("src")) {
        let source = fs::read_to_string(&path).unwrap();
        let file = path.strip_prefix(frontend).unwrap().display();
        for (line_index, line) in source.lines().enumerate() {
            for (index, _) in line.match_indices("dyn.") {
                let prefix = &line[..index];
                if prefix.ends_with(['!', '#']) || prefix.ends_with(".starts_with(\"") {
                    continue;
                }
                let mnemonic = line[index + "dyn.".len()..]
                    .split(|ch: char| !(ch.is_ascii_alphanumeric() || ch == '_' || ch == '.'))
                    .next()
                    .unwrap()
                    .trim_end_matches('.');
                // These are attributes on func.func or its arguments.
                if matches!(mnemonic, "closed" | "ordinary" | "realm_receiver") {
                    continue;
                }
                if mnemonic.is_empty() {
                    errors.insert(format!(
                        "{file}:{}: spell out the Dyn op name",
                        line_index + 1
                    ));
                } else if !registered.contains(mnemonic) {
                    errors.insert(format!(
                        "{file}:{}: unregistered op dyn.{mnemonic}",
                        line_index + 1
                    ));
                } else {
                    emitted.insert(mnemonic.to_owned());
                }
            }
        }
    }
    assert!(!emitted.is_empty(), "found no frontend Dyn operations");
    assert!(
        errors.is_empty(),
        "Dyn op names must match ODS:\n{}",
        errors.into_iter().collect::<Vec<_>>().join("\n")
    );
}
