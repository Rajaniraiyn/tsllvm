//! End-to-end: explicit exceptions (throw/catch/finally) with precise
//! payload tracking, propagation through clean frames, builtin Error,
//! RAII disposal on unwind, and async throw conversion. No LLVM landing
//! pads — flag + explicit edges (zero cost when nothing throws).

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

fn build_and_run_output(src: &str) -> std::process::Output {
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
    std::process::Command::new(&exe).output().unwrap()
}

#[test]
fn basic_catch() {
    let out = build_and_run(
        "function risky(n: number): number {\n  if (n < 0) { throw \"neg\"; }\n  return n;\n}\ntry {\n  console.log(risky(5));\n  console.log(risky(-1));\n} catch (e) {\n  console.log(\"caught\");\n}\nconsole.log(\"after\");\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "5\ncaught\nafter");
}

#[test]
fn error_payload_message() {
    let out = build_and_run(
        "function fail(n: number): number {\n  if (n == 0) { throw new Error(\"zero!\"); }\n  return 10 / n;\n}\ntry {\n  fail(0);\n} catch (e) {\n  console.log(e.message);\n}\n",
    );
    assert_eq!(out.trim(), "zero!");
}

#[test]
fn error_subclasses() {
    let out = build_and_run(
        "try {\n  throw new TypeError(\"bad type\");\n} catch (e) {\n  console.log(e.name);\n  console.log(e.message);\n}\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "TypeError\nbad type");
}

#[test]
fn finally_both_paths() {
    let out = build_and_run(
        "function f(n: number): number {\n  try {\n    if (n == 0) { throw 99; }\n    return n * 2;\n  } finally {\n    console.log(\"cleanup\");\n  }\n}\nconsole.log(f(21));\ntry {\n  console.log(f(0));\n} catch (e) {\n  console.log(e);\n}\nconsole.log(\"end\");\n",
    );
    assert_eq!(
        out.trim().replace("\r\n", "\n"),
        "cleanup\n42\ncleanup\n99\nend"
    );
}

#[test]
fn return_through_finally() {
    let out = build_and_run(
        "function f(n: number): number {\n  try {\n    return n * 2;\n  } finally {\n    console.log(\"fin\");\n  }\n}\nconsole.log(f(21));\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "fin\n42");
}

#[test]
fn nested_rethrow() {
    let out = build_and_run(
        "try {\n  try {\n    throw \"inner\";\n  } catch (e) {\n    console.log(e);\n    throw \"outer\";\n  }\n} catch (e) {\n  console.log(e);\n}\nconsole.log(\"end\");\n",
    );
    assert_eq!(
        out.trim().replace("\r\n", "\n"),
        "inner\nouter\nend"
    );
}

#[test]
fn propagation_through_clean_frames() {
    let out = build_and_run(
        "function boom(): number { throw 7; }\nfunction mid(): number { return boom(); }\ntry {\n  mid();\n} catch (e) {\n  console.log(e);\n}\n",
    );
    assert_eq!(out.trim(), "7");
}

#[test]
fn method_throws() {
    let out = build_and_run(
        "class Guard {\n  ok: number;\n  constructor() { this.ok = 1; }\n  run(n: number): number {\n    if (n < 0) { throw new Error(\"neg guard\"); }\n    return n;\n  }\n}\nlet g = new Guard();\ntry {\n  console.log(g.run(5));\n  console.log(g.run(-1));\n} catch (e) {\n  console.log(e.message);\n}\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "5\nneg guard");
}

#[test]
fn hof_throw_unwinds_loop() {
    let out = build_and_run(
        "let seen = 0;\ntry {\n  [1, 2, 3].forEach((x: number): number => {\n    seen = seen + 1;\n    if (x == 2) { throw \"two\"; }\n    return 0;\n  });\n} catch (e) {\n  console.log(e);\n}\nconsole.log(seen);\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "two\n2");
}

#[test]
fn using_disposes_on_unwind() {
    let out = build_and_run(
        "class Res {\n  v: number;\n  constructor() { this.v = 0; }\n  touch(): number { this.v = 1; return 0; }\n  dispose(): void { console.log(\"disposed\"); }\n}\nfunction f(): number {\n  using r = new Res();\n  r.touch();\n  throw \"boom\";\n}\ntry {\n  f();\n} catch (e) {\n  console.log(e);\n}\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "disposed\nboom");
}

#[test]
fn uncaught_traps_loudly() {
    let out = build_and_run_output("throw \"boom\";\n");
    assert!(!out.status.success());
    let err = String::from_utf8(out.stderr).unwrap();
    let combo = format!("{}{}", String::from_utf8(out.stdout).unwrap(), err);
    assert!(combo.contains("uncaught exception: boom"), "{combo}");
}

#[test]
fn async_throw_rejects() {
    // NOTE: `main` collides with the generated entry point — use `entry`.
    let out = build_and_run(
        "async function run(): Promise<number> {\n  throw 42;\n  return 0;\n}\nasync function entry(): Promise<number> {\n  try {\n    await run();\n  } catch (e) {\n    console.log(e);\n  }\n  return 0;\n}\nawait entry();\n",
    );
    assert_eq!(out.trim(), "42");
}

#[test]
fn catch_without_param() {
    let out = build_and_run(
        "try {\n  throw 1;\n} catch {\n  console.log(\"bare\");\n}\n",
    );
    assert_eq!(out.trim(), "bare");
}

#[test]
fn try_finally_without_catch() {
    let out = build_and_run(
        "function f(n: number): number {\n  try {\n    return n + 1;\n  } finally {\n    console.log(\"fin\");\n  }\n}\nconsole.log(f(1));\n",
    );
    assert_eq!(out.trim().replace("\r\n", "\n"), "fin\n2");
}
