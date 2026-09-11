//! End-to-end: newer syntax + wider globals.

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
fn switch_fallthrough_and_default() {
    let out = build_and_run(
        "let x = 2;\nswitch (x) {\n  case 1:\n    console.log(10);\n    break;\n  case 2:\n    console.log(20);\n  case 3:\n    console.log(30);\n    break;\n  default:\n    console.log(99);\n}\n",
    );
    assert_eq!(out.lines().collect::<Vec<_>>(), vec!["20", "30"]);
}

#[test]
fn do_while_runs_once_minimum() {
    let out = build_and_run("let i = 5;\ndo {\n  console.log(i);\n} while (i < 3);\n");
    assert_eq!(out.trim(), "5");
}

#[test]
fn for_in_yields_indices() {
    let out = build_and_run("let s = 0;\nfor (let k in [10, 20, 30]) {\n  s += k;\n}\nconsole.log(s);\n");
    assert_eq!(out.trim(), "3");
}

#[test]
fn optional_chaining() {
    let out = build_and_run(
        "class C { v: number; w: number; constructor(v: number) { this.v = v; this.w = 0; } get(): number { return this.v; } }\nlet c = new C(5);\nconsole.log(c?.v);\nconsole.log(c?.get());\nconsole.log(c?.missing);\n",
    );
    assert_eq!(out.lines().collect::<Vec<_>>(), vec!["5", "5", "0"]);
}

#[test]
fn templates_and_typeof() {
    let out = build_and_run(
        "let n = 42;\nconsole.log(`n=${n}!`);\nconsole.log(typeof n);\nconsole.log(typeof [1]);\n",
    );
    assert_eq!(
        out.lines().collect::<Vec<_>>(),
        vec!["n=42!", "number", "object"]
    );
}

#[test]
fn spread_and_array_builtins() {
    let out = build_and_run(
        "let a = [3, 1, 2];\na.push(0);\nconsole.log(a.pop());\nconsole.log(a.slice(1));\nconsole.log(a.indexOf(1));\nconsole.log(a.includes(9));\nlet b = [...a, 7];\nconsole.log(b.length);\nlet c = new Array(2);\nconsole.log(c.length);\nconsole.log(Array.isArray(c));\na.sort();\nconsole.log(a[0]);\n",
    );
    assert_eq!(
        out.lines().collect::<Vec<_>>(),
        vec!["0", "[1, 2]", "1", "0", "4", "2", "1", "1"]
    );
}

#[test]
fn number_process_assert() {
    let out = build_and_run(
        "console.log(Number.isInteger(4));\nconsole.log(Number.isNaN(1));\nconsole.assert(2 > 1, \"unseen\");\nconsole.log(Number.MAX_SAFE_INTEGER > 0);\n",
    );
    assert_eq!(
        out.lines().collect::<Vec<_>>(),
        vec!["1", "0", "1"]
    );
}

#[test]
fn const_enums_inline() {
    let out = build_and_run(
        "enum Color { Red, Green = 5, Blue = Red + Green }\nconsole.log(Color.Red);\nconsole.log(Color.Green);\nconsole.log(Color.Blue);\n",
    );
    assert_eq!(out.lines().collect::<Vec<_>>(), vec!["0", "5", "5"]);
}

#[test]
fn logical_assign_and_sequence() {
    let out = build_and_run(
        "let a = 0;\na ||= 5;\nconsole.log(a);\na &&= 10;\nconsole.log(a);\nlet t = (1, 2, 3);\nconsole.log(t);\nconsole.log(void 9);\n",
    );
    assert_eq!(
        out.lines().collect::<Vec<_>>(),
        vec!["5", "10", "3", "0"]
    );
}
