//! End-to-end: async functions, await, promises, timers.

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

#[test]
fn async_returns_resolved_promise() {
    let out = build_and_run(
        "async function add(a: number, b: number): number { return a + b; }\nconsole.log(await add(20, 22));\n",
    );
    assert_eq!(out.trim(), "42");
}

#[test]
fn await_values_and_tla() {
    let out = build_and_run("console.log(await 7);\n");
    assert_eq!(out.trim(), "7");
}

#[test]
fn then_chains_run_as_microtasks() {
    let out = build_and_run(
        "function dbl(x: number): number { return x * 2; }\nlet q = Promise.resolve(21).then(dbl);\nconsole.log(1);\nconsole.log(await q);\n",
    );
    // Callback deferred past the sync log (spec order).
    assert_eq!(out.lines().collect::<Vec<_>>(), vec!["1", "42"]);
}

#[test]
fn catch_recovers_rejections() {
    let out = build_and_run(
        "function fb(x: number): number { return x + 1; }\nlet p = Promise.reject(41).catch(fb);\nconsole.log(await p);\n",
    );
    assert_eq!(out.trim(), "42");
}

#[test]
fn finally_passes_value_through() {
    let out = build_and_run(
        "function eff(x: number): number { console.log(x * 10); return 0; }\nlet p = Promise.resolve(5).finally(eff);\nconsole.log(await p);\n",
    );
    assert_eq!(out.lines().collect::<Vec<_>>(), vec!["50", "5"]);
}

#[test]
fn timers_run_after_sync() {
    let out = build_and_run(
        "function t(): number { console.log(\"timer\"); return 0; }\nsetTimeout(t, 5);\nconsole.log(\"sync\");\n",
    );
    assert_eq!(out.lines().collect::<Vec<_>>(), vec!["sync", "timer"]);
}

#[test]
fn unhandled_rejection_traps() {
    let dir = tempfile::tempdir().unwrap();
    let obj = dir.path().join("t.o");
    let exe = dir.path().join("t");
    Compiler::new(OptLevel::None, false)
        .compile_object(
            "Promise.reject(1);\nconsole.log(0);\n",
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
    assert!(!out.status.success(), "unhandled rejection must trap");
}
