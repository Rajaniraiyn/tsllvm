//! End-to-end: static imports, entry guards, and honest errors.

use tsllvm::codegen::OptLevel;
use tsllvm::Compiler;

fn build_and_run_entry(entry: &std::path::Path) -> String {
    let dir = tempfile::tempdir().unwrap();
    let obj = dir.path().join("t.o");
    let exe = dir.path().join("t");
    Compiler::new(OptLevel::None, false)
        .compile_entry(
            &entry.to_string_lossy(),
            Some((
                &obj.to_string_lossy(),
                inkwell::OptimizationLevel::None,
            )),
        )
        .unwrap();
    tsllvm::optimizer::link_executable(
        &obj.to_string_lossy(),
        &exe.to_string_lossy(),
    )
    .unwrap();
    let out = std::process::Command::new(&exe).output().unwrap();
    assert!(out.status.success());
    String::from_utf8(out.stdout).unwrap()
}

fn write(dir: &tempfile::TempDir, name: &str, src: &str) -> std::path::PathBuf {
    let p = dir.path().join(name);
    std::fs::write(&p, src).unwrap();
    p
}

#[test]
fn named_imports_and_entry_guard() {
    let out = build_and_run_entry(std::path::Path::new("examples/imports_main.ts"));
    let lines: Vec<&str> = out.lines().collect();
    assert_eq!(lines[0], "42");
    assert_eq!(lines[1], "7");
    assert!(lines.contains(&"entry"));
    assert!(!out.contains("should not print on import"));
    assert!(out.contains("imports_main.ts"));
}

#[test]
fn default_import() {
    let out = build_and_run_entry(std::path::Path::new("examples/mixed_main.ts"));
    assert_eq!(out.lines().collect::<Vec<_>>(), vec!["7", "42"]);
}

#[test]
fn dynamic_import_is_a_clear_error() {
    let err = Compiler::new(OptLevel::None, false)
        .compile_source("let x = import(\"./lib.ts\");\n", "t.ts")
        .unwrap_err();
    assert!(err.to_string().contains("async module loader"), "{err}");
}

#[test]
fn namespace_import_is_a_clear_error() {
    let dir = tempfile::tempdir().unwrap();
    write(&dir, "lib.ts", "export const a = 1;\n");
    let main = write(&dir, "main.ts", "import * as ns from \"./lib.ts\";\nconsole.log(1);\n");
    let err = Compiler::new(OptLevel::None, false)
        .compile_entry(&main.to_string_lossy(), None)
        .unwrap_err();
    assert!(err.to_string().contains("module records"), "{err}");
}

#[test]
fn circular_imports_rejected() {
    let dir = tempfile::tempdir().unwrap();
    write(&dir, "a.ts", "import { b } from \"./b.ts\";\nexport const a = 1;\nconsole.log(b);\n");
    let main = write(&dir, "b.ts", "import { a } from \"./a.ts\";\nexport const b = 2;\nconsole.log(a);\n");
    let err = Compiler::new(OptLevel::None, false)
        .compile_entry(&main.to_string_lossy(), None)
        .unwrap_err();
    assert!(err.to_string().contains("circular"), "{err}");
}

#[test]
fn collisions_are_loud() {
    let dir = tempfile::tempdir().unwrap();
    write(&dir, "lib.ts", "export function dup() { return 1; }\n");
    let main = write(
        &dir,
        "main.ts",
        "import { dup } from \"./lib.ts\";\nfunction dup() { return 2; }\nconsole.log(dup());\n",
    );
    let err = Compiler::new(OptLevel::None, false)
        .compile_entry(&main.to_string_lossy(), None)
        .unwrap_err();
    assert!(err.to_string().contains("collides"), "{err}");
}
