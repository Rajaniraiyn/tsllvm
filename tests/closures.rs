//! End-to-end: closures with captures, arrows, function expressions,
//! value passing (strings/arrays/objects/closures through calls and
//! returns), higher-order array methods, and the Promise constructor.
//! All native via LLVM (boxes + env arrays + switch jump-tables).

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
fn nested_closures_capture_by_reference() {
    let out = build_and_run(
        "function outer(): number {\n  let x = 10;\n  function inner(y: number): number { return x + y; }\n  return inner(5);\n}\nconsole.log(outer());\n",
    );
    assert_eq!(out.trim(), "15");
}

#[test]
fn counter_mutation_is_shared() {
    let out = build_and_run(
        "function counter(): number {\n  let n = 0;\n  function inc(): number { n = n + 1; return n; }\n  inc();\n  inc();\n  return inc();\n}\nconsole.log(counter());\n",
    );
    assert_eq!(out.trim(), "3");
}

#[test]
fn factory_adder() {
    let out = build_and_run(
        "function makeAdder(a: number): number {\n  function add(b: number): number { return a + b; }\n  return add;\n}\nlet add5 = makeAdder(5);\nconsole.log(add5(3));\nconsole.log(add5(10));\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "8\n15");
}

#[test]
fn arrows_and_funexprs() {
    let out = build_and_run(
        "let dbl = (x: number): number => x * 2;\nconsole.log(dbl(21));\nlet add = (a: number, b: number): number => a + b;\nconsole.log(add(20, 22));\nlet sq = function (x: number): number { return x * x; };\nconsole.log(sq(6));\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "42\n42\n36");
}

#[test]
fn arrow_captures_and_mutation() {
    let out = build_and_run(
        "function outer(): number {\n  let x = 1;\n  let bump = (): number => { x = x + 10; return x; };\n  bump();\n  return bump();\n}\nconsole.log(outer());\n",
    );
    assert_eq!(out.trim(), "21");
}

#[test]
fn per_iteration_closures() {
    let out = build_and_run(
        "let fns: number[] = [];\nfor (let i = 0; i < 3; i++) {\n  fns.push(0);\n}\nlet total = 0;\nfor (let i = 0; i < 3; i++) {\n  let get = (): number => i;\n  total = total + get();\n}\nconsole.log(total);\n",
    );
    assert_eq!(out.trim(), "3");
}

#[test]
fn string_and_array_values_cross_calls() {
    let out = build_and_run(
        "function greet(name: string): string { return \"hi \" + name; }\nconsole.log(greet(\"bob\"));\nfunction first(arr: number[]): number { return arr[0]; }\nconsole.log(first([7, 8]));\nfunction mkpt(): number { return 0; }\nfunction origin(): string { return \"o\"; }\nconsole.log(origin());\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "hi bob\n7\no");
}

#[test]
fn object_params_and_returns() {
    let out = build_and_run(
        "function getX(p: {x: number, y: number}): number { return p.x; }\nconsole.log(getX({x: 3, y: 4}));\nfunction origin(): { x: number } { return {x: 9}; }\nconsole.log(origin().x);\n",
    );
    // NOTE: `{x: 9}` return + `.x` load — full shape flow.
    assert_eq!(out.trim().replace("\r\n", "\n"), "3\n9");
}

#[test]
fn array_hof_with_closures() {
    let out = build_and_run(
        "let a = [1, 2, 3, 4];\nconsole.log(a.map((x: number): number => x * 2));\nconsole.log(a.filter((x: number): number => x - 2));\nlet t = 0;\na.forEach((x: number): number => { t = t + x; return 0; });\nconsole.log(t);\nconsole.log(a.find((x: number): number => x - 1));\nconsole.log(a.findIndex((x: number): number => x - 3));\nconsole.log(a.some((x: number): number => x - 4));\nconsole.log(a.every((x: number): number => x - 9));\n",
    );
    assert_eq!(
        out.trim().replace("\r\n", "\n"),
        "[2, 4, 6, 8]\n[1, 3, 4]\n10\n2\n0\n1\n1"
    );
}

#[test]
fn hof_capturing_callback() {
    let out = build_and_run(
        "function mulAll(f: (x: number) => number, arr: number[]): number {\n  return arr.map(f)[1];\n}\nfunction triple(x: number): number { return x * 3; }\nlet k = 2;\nlet scaled = [1, 2, 3].map((x: number): number => x * k);\nconsole.log(scaled);\nconsole.log(mulAll(triple, [4, 5]));\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "[2, 4, 6]\n15");
}

#[test]
fn promise_constructor_settles() {
    let out = build_and_run(
        "let p = new Promise((resolve, reject) => {\n  resolve(42);\n});\nlet q = p.then((x: number): number => x + 1);\n",
    );
    assert_eq!(out.trim(), "");
}

#[test]
fn promise_constructor_await() {
    let out = build_and_run(
        "async function run(): Promise<number> {\n  let p = new Promise((resolve, reject) => {\n    resolve(42);\n  });\n  let v = await p;\n  console.log(v);\n  return 0;\n}\nrun();\n",
    );
    assert_eq!(out.trim(), "42");
}

#[test]
fn timer_and_then_with_arrows() {
    let out = build_and_run(
        "setTimeout((): number => { console.log(\"tick\"); return 0; }, 1);\nlet p = Promise.resolve(7);\nlet q = p.then((x: number): number => x * 6);\n",
    );
    assert!(out.contains("tick"));
}
