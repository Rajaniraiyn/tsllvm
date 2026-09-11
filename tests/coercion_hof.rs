//! End-to-end: coercion quirks, bitwise, tail calls, first-class functions.
//! All native via LLVM (ToNumber/ToString in bitcode-linked runtime,
//! integer ALU for bitwise, `tail` calls, switch jump-tables for indirections).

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
fn loose_equality_coerces() {
    let out = build_and_run(
        "console.log(\"1\" == 1);\nconsole.log(\"1\" === 1);\nconsole.log(0 == false);\nconsole.log(\"\" == 0);\nconsole.log(\"a\" == 1);\nconsole.log(\"a\" === \"a\");\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "1\n0\n1\n1\n0\n1");
}

#[test]
fn bitwise_ops_are_native() {
    let out = build_and_run(
        "console.log(5 & 3);\nconsole.log(5 | 2);\nconsole.log(5 ^ 1);\nconsole.log(~5);\nconsole.log(8 << 2);\nconsole.log(-8 >> 2);\nconsole.log(-\"5\");\nconsole.log(!\"\");\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "1\n7\n4\n-6\n32\n-2\n-5\n1");
}

#[test]
fn string_plus_and_compound() {
    let out = build_and_run(
        "let a = [1, 2];\nconsole.log(a + 1);\nconsole.log([1] + [2]);\nlet s: string = \"n=\";\ns += 42;\nconsole.log(s);\nlet n = 2;\nn **= 3;\nconsole.log(n);\n",
    );
    assert_eq!(
        out.trim().replace("\r\n", "\n"),
        "1,21\n12\nn=42\n8"
    );
}

#[test]
fn tail_recursion_does_not_grow() {
    let out = build_and_run(
        "function sum(n: number, acc: number): number {\n  if (n == 0) { return acc; }\n  return sum(n - 1, acc + n);\n}\nconsole.log(sum(100, 0));\nfunction count(n: number): number {\n  if (n == 0) { return 0; }\n  return count(n - 1);\n}\nconsole.log(count(10000));\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "5050\n0");
}

#[test]
fn functions_are_first_class() {
    let out = build_and_run(
        "function double(x: number): number { return x * 2; }\nfunction triple(x: number): number { return x * 3; }\nlet f = double;\nconsole.log(f(21));\nf = triple;\nconsole.log(f(14));\nconsole.log(f == f);\nconsole.log(f != double);\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "42\n42\n1\n1");
}

#[test]
fn factories_return_functions() {
    let out = build_and_run(
        "function double(x: number): number { return x * 2; }\nfunction triple(x: number): number { return x * 3; }\nfunction pick(n: number): number {\n  if (n == 0) { return double; }\n  return triple;\n}\nlet h = pick(0);\nconsole.log(h(10));\nlet i = pick(1);\nconsole.log(i(10));\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "20\n30");
}

#[test]
fn higher_order_apply() {
    let out = build_and_run(
        "function double(x: number): number { return x * 2; }\nfunction apply(f: number, x: number): number { return f(x); }\nconsole.log(apply(double, 21));\n",
    );
    assert_eq!(out.trim(), "42");
}
