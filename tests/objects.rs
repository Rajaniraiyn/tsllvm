//! End-to-end: objects, classes, collections, generators, `using`.

use tsllvm::codegen::OptLevel;
use tsllvm::Compiler;

fn build_and_run(src: &str) -> String {
    let dir = tempfile::tempdir().unwrap();
    let obj = dir.path().join("t.o");
    let exe = dir.path().join("t");
    Compiler::new(OptLevel::None, false)
        .compile_object(
            src,
            "test.ts",
            &obj.to_string_lossy(),
            inkwell::OptimizationLevel::None,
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

fn build_and_run_expect_trap(src: &str) {
    let dir = tempfile::tempdir().unwrap();
    let obj = dir.path().join("t.o");
    let exe = dir.path().join("t");
    Compiler::new(OptLevel::None, false)
        .compile_object(
            src,
            "test.ts",
            &obj.to_string_lossy(),
            inkwell::OptimizationLevel::None,
        )
        .unwrap();
    tsllvm::optimizer::link_executable(
        &obj.to_string_lossy(),
        &exe.to_string_lossy(),
    )
    .unwrap();
    let out = std::process::Command::new(&exe).output().unwrap();
    assert!(!out.status.success(), "expected a trap, exited cleanly");
}

#[test]
fn objects_round_trip() {
    let out = build_and_run(
        "let o = { x: 1, y: [10, 20] };\no.x = 5;\nconsole.log(o.x + o.y[1]);\n",
    );
    assert_eq!(out.trim(), "25");
}

#[test]
fn classes_and_methods() {
    let out = build_and_run(
        "class P { x = 0; constructor(v: number) { this.x = v; } get(): number { return this.x * 2; } }\nlet p = new P(21);\nconsole.log(p.get());\n",
    );
    assert_eq!(out.trim(), "42");
}

#[test]
fn set_map_behave() {
    let out = build_and_run(
        "let s = new Set([1, 2, 2]);\nconsole.log(s.size);\nlet m = new Map();\nm.set(1, 9);\nconsole.log(m.get(1));\nconsole.log(m.get(2));\n",
    );
    assert_eq!(out.lines().collect::<Vec<_>>(), vec!["2", "9", "0"]);
}

#[test]
fn generators_yield_and_iterate() {
    let out = build_and_run(
        "function* g() { yield 1; yield 2; }\nlet total = 0;\nfor (let v of g()) { total += v; }\nconsole.log(total);\n",
    );
    assert_eq!(out.trim(), "3");
}

#[test]
fn using_disposes_at_scope_exit() {
    let out = build_and_run(
        "class R { n: number; constructor(n: number) { this.n = n; } dispose(): number { console.log(this.n); return 0; } }\n{ using a = new R(1); using b = new R(2); }\nconsole.log(0);\n",
    );
    // LIFO: b disposed before a.
    assert_eq!(out.lines().collect::<Vec<_>>(), vec!["2", "1", "0"]);
}

#[test]
fn cycles_hold() {
    let out = build_and_run(
        "class N { v: number; next: N; constructor(v: number) { this.v = v; } }\nlet a = new N(1);\nlet b = new N(2);\na.next = b;\nb.next = a;\nconsole.log(a.next.next.v);\n",
    );
    assert_eq!(out.trim(), "1");
}

#[test]
fn oob_traps() {
    build_and_run_expect_trap("let a = [1];\nconsole.log(a[5]);\n");
}

#[test]
fn null_field_traps() {
    build_and_run_expect_trap(
        "class N { v: number; next: N; constructor(v: number) { this.v = v; } }\nlet a = new N(1);\nconsole.log(a.next.v);\n",
    );
}

#[test]
fn autofree_promotes_clean_literals() {
    let out = Compiler::new(OptLevel::None, false)
        .compile_source("let a = [1, 2];\nconsole.log(a[0]);\n", "t.ts")
        .unwrap();
    assert!(
        out.prune_notes.iter().any(|n| n.contains("stack-promoted")),
        "{:?}",
        out.prune_notes,
    );
    assert!(!out.llvm_ir.contains("malloc"), "locals-only IR must be malloc-free");
}
