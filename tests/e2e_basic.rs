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
