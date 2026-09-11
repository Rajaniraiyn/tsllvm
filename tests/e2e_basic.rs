//! End-to-end: TS source → native exe → expected stdout.

use std::fs;

use tsllvm::codegen::OptLevel;
use tsllvm::Compiler;

fn build_and_run(src: &str) -> String {
    let dir = tempfile::tempdir().unwrap();
    let obj = dir.path().join("t.o");
    let exe = dir.path().join("t");
    let compiler = Compiler::new(OptLevel::None, false);
    compiler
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
fn vars_and_console_log() {
    let out = build_and_run(
        "let x: number = 40;\nlet y = 2;\nconsole.log(x + y);\n",
    );
    assert_eq!(out.trim(), "42");
}

#[test]
fn functions_and_control_flow() {
    let src = fs::read_to_string("examples/basic.ts").unwrap();
    let out = build_and_run(&src);
    let lines: Vec<&str> = out.lines().collect();
    assert_eq!(lines[0], "hello 42");
    assert!(lines.contains(&"big"));
    assert!(lines.contains(&"2"));
}

fn compile_ir(src: &str) -> tsllvm::codegen::CompileOutput {
    Compiler::new(OptLevel::None, false)
        .compile_source(src, "test.ts")
        .unwrap()
}

#[test]
fn rejects_semantic_early_errors() {
    let error = Compiler::new(OptLevel::None, false)
        .compile_source("let value = 1; let value = 2;", "test.ts")
        .expect_err("duplicate lexical declarations must fail");
    assert!(
        error.to_string().contains("semantic analysis failed"),
        "{error:#}"
    );
}

/// Escape-analysis guarantee (Rust/Go lesson): the numeric core must not
/// emit any heap allocation or GC hook — everything is a stack slot that
/// `mem2reg` can promote.
#[test]
fn numeric_core_allocates_nothing_on_heap() {
    let out = compile_ir(&fs::read_to_string("examples/basic.ts").unwrap());
    for token in ["malloc", "free(", "gcroot", "statepoint", "gc.statepoint"] {
        assert!(
            !out.llvm_ir.contains(token),
            "heap/GC op leaked into numeric IR: {token}",
        );
    }
}

/// Defined functions carry `nounwind` (no unwinding in the numeric core),
/// unblocking LICM/inlining across call sites.
#[test]
fn functions_are_nounwind() {
    let out = compile_ir("function add(a: number, b: number): number { return a + b; }\nconsole.log(add(1, 2));\n");
    assert!(out.llvm_ir.contains("nounwind"), "{}", out.llvm_ir);
}

/// Zig-`comptime` lesson: nested constant exprs fold before LLVM.
#[test]
fn nested_const_exprs_fold() {
    let out = compile_ir("console.log((2 + 3) * 4 + -1);\n");
    assert!(
        out.prune_notes.iter().any(|n| n.starts_with("folded const")),
        "{:?}",
        out.prune_notes,
    );
    assert!(out.llvm_ir.contains("1.900000e+01"),
        "expected folded 19.0 constant in IR");
}
