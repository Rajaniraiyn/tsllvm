#![cfg(all(feature = "backend", target_os = "linux"))]

use std::fs;
use std::os::unix::fs::PermissionsExt;
use std::path::{Path, PathBuf};
use std::process::{Command, Output, Stdio};
use tsllvm::driver::Scratch;
use tsllvm_backend::RUNTIME_TARGET;

struct Test {
    scratch: Scratch,
    input: PathBuf,
}

impl Test {
    fn new() -> Self {
        let scratch = Scratch::new().unwrap();
        let input = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../tests/e2e/tooling/driver.js");
        Self { scratch, input }
    }

    fn path(&self, name: &str) -> PathBuf {
        self.scratch.path().join(name)
    }

    fn build(&self, args: &[&str]) -> Output {
        self.build_command(args).output().unwrap()
    }

    fn build_command(&self, args: &[&str]) -> Command {
        let mut command = self.command();
        command.arg("build").arg(&self.input).args(args);
        command
    }

    fn command(&self) -> Command {
        let mut command = Command::new(env!("CARGO_BIN_EXE_tsllvm"));
        command
            .current_dir(self.scratch.path())
            .env("XDG_CACHE_HOME", self.path("cache"));
        command
    }

    fn oracle(&self) -> Vec<u8> {
        checked(Command::new("node").arg(&self.input).output().unwrap()).stdout
    }

    fn run(&self, name: &str) -> Vec<u8> {
        checked(Command::new(self.path(name)).output().unwrap()).stdout
    }

    fn tool(&self, name: &str, args: &[&str]) -> Output {
        checked(
            Command::new(name)
                .env("LC_ALL", "C")
                .current_dir(self.scratch.path())
                .args(args)
                .output()
                .unwrap(),
        )
    }
}

#[track_caller]
fn checked(output: Output) -> Output {
    assert!(
        output.status.success(),
        "{}\nstdout: {}\nstderr: {}",
        output.status,
        String::from_utf8_lossy(&output.stdout),
        String::from_utf8_lossy(&output.stderr)
    );
    output
}

#[test]
fn rejects_incompatible_lowered_intrinsic_abi() {
    use tsllvm_backend::{CompileOptions, Outputs, ValueEncoding, compile};

    let test = Test::new();
    let path = test.path("artifact.ll");
    for value_encoding in [ValueEncoding::Nanbox, ValueEncoding::Jsc] {
        let error = compile(
            "module { llvm.func @tsllvm_rt_math_abs(i64, i64) -> i64 }",
            value_encoding.runtime(),
            &CompileOptions {
                value_encoding,
                ..Default::default()
            },
            Outputs {
                llvm_ir: Some(&path),
                ..Default::default()
            },
        )
        .unwrap_err();
        assert_eq!(
            error,
            "incompatible lowered intrinsic ABI symbol: tsllvm_rt_math_abs"
        );
        assert!(!path.exists());
    }
}

#[test]
fn precompiled_runtime_preserves_read_only_watchpoint_contracts() {
    use tsllvm_backend::{CompileOptions, OptLevel, Outputs, ValueEncoding, compile};

    let test = Test::new();
    let path = test.path("watchpoint.ll");
    compile(
        r#"module {
          llvm.func @tsllvm_rt_intrinsic_pristine(i64) -> i32
          llvm.func @mutate()
          llvm.func @output(i32)
          llvm.func @iterations() -> i32
          llvm.func internal @invariant_loop(%limit: i32) -> i32
              attributes {passthrough = ["noinline"]} {
            %zero = llvm.mlir.constant(0 : i32) : i32
            %one = llvm.mlir.constant(1 : i32) : i32
            %id = llvm.mlir.constant(0 : i64) : i64
            %run = llvm.icmp "ne" %limit, %zero : i32
            llvm.cond_br %run, ^loop(%zero, %zero : i32, i32), ^exit(%zero : i32)
          ^loop(%index: i32, %total: i32):
            %guard = llvm.call @tsllvm_rt_intrinsic_pristine(%id) : (i64) -> i32
            %sum = llvm.add %total, %guard : i32
            %next = llvm.add %index, %one : i32
            %again = llvm.icmp "ult" %next, %limit : i32
            llvm.cond_br %again, ^loop(%next, %sum : i32, i32), ^exit(%sum : i32)
          ^exit(%answer: i32):
            llvm.return %answer : i32
          }
          llvm.func @tsjs_main() {
            %id = llvm.mlir.constant(0 : i64) : i64
            %before = llvm.call @tsllvm_rt_intrinsic_pristine(%id) : (i64) -> i32
            %same = llvm.call @tsllvm_rt_intrinsic_pristine(%id) : (i64) -> i32
            llvm.call @mutate() : () -> ()
            %after = llvm.call @tsllvm_rt_intrinsic_pristine(%id) : (i64) -> i32
            %twice = llvm.add %before, %same : i32
            %sum = llvm.add %twice, %after : i32
            llvm.call @output(%sum) : (i32) -> ()
            %count = llvm.call @iterations() : () -> i32
            %total = llvm.call @invariant_loop(%count) : (i32) -> i32
            llvm.call @output(%total) : (i32) -> ()
            llvm.return
          }
        }"#,
        ValueEncoding::Nanbox.runtime(),
        &CompileOptions {
            optimization: OptLevel::O2,
            separate_runtime: true,
            ..Default::default()
        },
        Outputs {
            llvm_ir: Some(&path),
            ..Default::default()
        },
    )
    .unwrap();
    let ir = std::fs::read_to_string(path).unwrap();
    let function = |name: &str| {
        ir.split("define ")
            .find(|part| part.lines().next().is_some_and(|line| line.contains(name)))
            .unwrap_or_else(|| panic!("missing {name} in {ir}"))
            .split("\n}")
            .next()
            .unwrap()
    };
    let main = function("@tsjs_main(");
    let reads: Vec<_> = main
        .lines()
        .enumerate()
        .filter_map(|(i, line)| {
            (line.contains("call") && line.contains("@tsllvm_rt_intrinsic_pristine(")).then_some(i)
        })
        .collect();
    assert_eq!(reads.len(), 2, "{ir}");
    let mutation = main
        .lines()
        .position(|line| line.contains("call void @mutate("))
        .unwrap();
    assert!(reads[0] < mutation && mutation < reads[1], "{ir}");
    let loop_body = function("@invariant_loop(");
    let guard = loop_body.find("@tsllvm_rt_intrinsic_pristine(").unwrap();
    if let Some(first_phi) = loop_body.find("phi i32") {
        assert!(guard < first_phi, "{loop_body}");
    }
}

#[test]
fn multiple_artifacts_share_one_build_and_execute_like_node() {
    let test = Test::new();
    let result = checked(test.build(&[
        "--emit=tokens,ast,dyn,mlir-llvm,llvm-ir,bc,asm,obj,exe",
        "--print=size",
        "-o",
        "artifact",
        "--keep-temps",
        "snapshots",
        "-Os",
        "-v",
    ]));
    let stderr = String::from_utf8(result.stderr).unwrap();
    assert!(stderr.contains("emit assembly"));
    assert!(stderr.contains("emit object"));
    assert!(stderr.contains("link:"));
    let saved_dir = stderr
        .lines()
        .find_map(|line| line.strip_prefix("tsllvm: keeping intermediates in "))
        .unwrap();

    let text = |name| fs::read_to_string(test.path(name)).unwrap();
    let tokens: serde_json::Value = serde_json::from_str(&text("artifact.tokens.json")).unwrap();
    assert!(
        tokens
            .as_array()
            .unwrap()
            .iter()
            .any(|token| token["text"] == "console")
    );
    let ast: serde_json::Value = serde_json::from_str(&text("artifact.ast.json")).unwrap();
    assert_eq!(ast["type"], "Program");
    for file in ["artifact.tokens.json", "artifact.ast.json", "artifact.exe"] {
        let bytes = fs::metadata(test.path(file)).unwrap().len();
        assert!(
            stderr
                .lines()
                .any(|line| line == format!("tsllvm-size: {bytes} bytes {file}"))
        );
    }
    assert!(text("artifact.mlir").contains("dyn."));
    assert!(text("artifact.llvm.mlir").contains("llvm.func @tsjs_main"));
    let ir = text("artifact.ll");
    assert!(ir.contains("@main(") && ir.contains("optsize") && !ir.contains("minsize"));
    assert!(!ir.contains("tsllvm_rt_stack_format_frame"));
    assert!(text("artifact.s").contains("main:"));
    assert!(
        fs::read(test.path("artifact.bc"))
            .unwrap()
            .starts_with(b"BC\xc0\xde")
    );
    assert!(
        fs::read(test.path("artifact.o"))
            .unwrap()
            .starts_with(b"\x7fELF")
    );
    for (saved, emitted) in [
        ("program.mlir", "artifact.mlir"),
        ("program.llvm.mlir", "artifact.llvm.mlir"),
        ("program.ll", "artifact.ll"),
        ("program.o", "artifact.o"),
    ] {
        assert_eq!(
            fs::read(test.path(saved_dir).join(saved)).unwrap(),
            fs::read(test.path(emitted)).unwrap()
        );
    }
    assert_eq!(test.run("artifact.exe"), test.oracle());
}

#[test]
fn host_o0_executable_matches_the_bitcode_build_for_both_encodings() {
    let test = Test::new();
    let oracle = test.oracle();
    for encoding in ["-Cvalue-encoding=nanbox", "-Cvalue-encoding=jsc"] {
        let build = |output: &str, emit: &str| {
            let args = ["-O0", encoding, emit, "-o", output, "-v"];
            let result = checked(
                test.command()
                    .env_remove("TSLLVM_CC")
                    .arg("build")
                    .arg(&test.input)
                    .args(args)
                    .output()
                    .unwrap(),
            );
            String::from_utf8(result.stderr).unwrap()
        };
        assert!(build("separate", "--emit=exe").contains("runtime.o"));
        assert!(build("linked", "--emit=llvm-ir,exe").contains("link runtime bitcode"));
        assert_eq!(test.run("separate"), oracle);
        assert_eq!(test.run("linked.exe"), oracle);
    }
}

#[test]
fn stage_only_builds_and_derived_names() {
    let test = Test::new();
    checked(test.build(&["--kind=obj", "--linker=does-not-exist", "-Oz"]));
    assert!(test.path("driver.o").is_file());
    assert!(!test.path("driver.exe").exists());

    let result = checked(test.build(&["--emit=dyn", "-o", "-", "--target=invalid"]));
    assert!(String::from_utf8(result.stdout).unwrap().contains("dyn."));
    assert!(!test.path("driver.mlir").exists());

    let result = test.build(&["--emit=exe", "-o", "-"]);
    assert_eq!(result.status.code(), Some(2));
    assert!(String::from_utf8_lossy(&result.stderr).contains("TSL0001"));

    let result = test.build(&["--kind=staticlib"]);
    assert_eq!(result.status.code(), Some(1));
    assert!(
        String::from_utf8(result.stderr)
            .unwrap()
            .contains("C exports")
    );
}

#[test]
fn pass_pipeline_and_passthrough_options() {
    let test = Test::new();
    let result = checked(test.build(&[
        "--emit=llvm-ir,exe",
        "-Cvalue-encoding=jsc",
        "--pipeline=builtin.module(canonicalize,tsllvm-lower-to-llvm)",
        "-Xmlir",
        "--mlir-print-ir-after-all",
        "-Xllvm",
        "-print-after-all",
        // Check pass instrumentation on the program without dumping the
        // entire linked runtime after each pass.
        "-Xllvm=-filter-print-funcs=main",
        "-Xllvm=-inline-threshold=500",
        "--print=passes",
        "--time-passes",
        "-O0",
    ]));
    let stderr = String::from_utf8(result.stderr).unwrap();
    assert!(stderr.contains("MLIR pipeline:"));
    assert!(stderr.contains("LLVM pipeline:"));
    assert!(stderr.contains("IR Dump After Canonicalizer"));
    assert!(stderr.contains("IR Dump After AlwaysInlinerPass"));
    assert!(stderr.contains("Pass execution timing report"));
    assert!(test.path("driver.ll").is_file());
    assert_eq!(test.run("driver.exe"), test.oracle());

    let result = test.build(&["--emit=mlir-llvm", "-Xllvm", "--tsllvm-unknown-option"]);
    assert_eq!(result.status.code(), Some(1));
    assert!(
        String::from_utf8(result.stderr)
            .unwrap()
            .contains("invalid MLIR/LLVM options")
    );
    let result = test.build(&[
        "--emit=mlir-llvm",
        "--pipeline=builtin.module(canonicalize)",
    ]);
    assert_eq!(result.status.code(), Some(1));
    assert!(
        String::from_utf8(result.stderr)
            .unwrap()
            .contains("did not lower all operations")
    );
}

#[test]
fn debug_levels_emit_dwarf_for_original_source_files() {
    let mut test = Test::new();
    test.input = test.input.with_file_name("locations").join("main.mjs");
    for (opt, flags) in [("-O0", &["-C", "debuginfo=1"][..]), ("-O2", &["-g"][..])] {
        let mut args = vec![opt, "--emit=obj", "-o", "debug.o"];
        args.extend(flags);
        checked(test.build(&args));
        test.tool("llvm-dwarfdump", &["--verify", "debug.o"]);
        let dump = test.tool("llvm-dwarfdump", &["--debug-line", "debug.o"]);
        let lines = String::from_utf8(dump.stdout).unwrap();
        assert!(lines.contains("report.mjs"), "{lines}");
        assert!(lines.contains("main.mjs"), "{lines}");
        let has_position = |line, column| {
            lines.lines().any(|row| {
                let mut columns = row.split_whitespace();
                columns.next().is_some_and(|value| value.starts_with("0x"))
                    && columns.next() == Some(line)
                    && columns.next() == Some(column)
            })
        };
        assert!(has_position("2", "3"), "{lines}");
        assert!(has_position("3", "1"), "{lines}");
    }

    checked(test.build(&["-O0", "--emit=obj", "-o", "default.o"]));
    checked(test.build(&[
        "-O0",
        "-g",
        "-C",
        "debuginfo=0",
        "--emit=obj",
        "-o",
        "off.o",
    ]));
    assert_eq!(
        fs::read(test.path("default.o")).unwrap(),
        fs::read(test.path("off.o")).unwrap()
    );
    let dump = test.tool("llvm-dwarfdump", &["--debug-line", "off.o"]);
    assert!(!String::from_utf8_lossy(&dump.stdout).contains("report.mjs"));

    let invalid = test.build(&["-C", "debuginfo=3"]);
    assert_eq!(invalid.status.code(), Some(2));
    assert!(String::from_utf8_lossy(&invalid.stderr).contains("debuginfo expects"));
}

#[test]
fn nested_logical_stack_frames_match_node() {
    let mut test = Test::new();
    test.input = test.input.with_file_name("_stack").join("frames.mjs");
    let path = test.input.canonicalize().unwrap();
    let url = url::Url::from_file_path(path).unwrap();
    let source = format!(
        r#"module {{
          func.func private @tsllvm_rt_stack_site_at(i64) -> !dyn.stack_pc
          func.func @capture() {{
            %named = dyn.stack.site "capture", loc("{url}":2:10)
            %inner = dyn.stack.enter %named
            %zero = arith.constant 0 : i64
            %one = arith.constant 1 : i64
            %current = func.call @tsllvm_rt_stack_site_at(%zero) : (i64) -> !dyn.stack_pc
            %caller = func.call @tsllvm_rt_stack_site_at(%one) : (i64) -> !dyn.stack_pc
            %first = dyn.stack.format_frame %current
            %second = dyn.stack.format_frame %caller
            dyn.print(%first)
            dyn.print(%second)
            dyn.stack.leave %inner
            return
          }}
          func.func @tsjs_main() {{
            %anonymous = dyn.stack.site "", loc("{url}":4:16)
            %outer = dyn.stack.enter %anonymous
            func.call @capture() : () -> ()
            %zero = arith.constant 0 : i64
            %restored = func.call @tsllvm_rt_stack_site_at(%zero) : (i64) -> !dyn.stack_pc
            %again = dyn.stack.format_frame %restored
            dyn.print(%again)
            dyn.stack.leave %outer
            return
          }}
        }}"#
    );
    assert_eq!(run_stack_program(&test, &source), test.oracle());
}

#[test]
fn captured_stack_is_formatted_at_first_read() {
    let mut test = Test::new();
    test.input = test.input.with_file_name("_stack").join("snapshot.mjs");
    let path = test.input.canonicalize().unwrap();
    let url = url::Url::from_file_path(path).unwrap();
    let source = format!(
        r#"module {{
          func.func @capture(%target: !dyn.value) -> !dyn.value {{
            %site = dyn.stack.site "capture", loc("{url}":2:9)
            %frame = dyn.stack.enter %site
            %result = dyn.stack.capture %target
            dyn.stack.leave %frame
            return %result : !dyn.value
          }}
          func.func @tsjs_main() {{
            %error = dyn.realm.get "Error", 0
            %limit = dyn.string "stackTraceLimit"
            %two = dyn.number 2.0
            %initial = dyn.object.set %error, %limit, %two, 1
            %target = dyn.object.new
            %message = dyn.string "message"
            %before = dyn.string "before"
            %object = dyn.object.define %target, %message, %before, 0
            %site = dyn.stack.site "", loc("{url}":6:1)
            %frame = dyn.stack.enter %site
            %captured = func.call @capture(%target) : (!dyn.value) -> !dyn.value
            dyn.stack.leave %frame
            %zero = dyn.number 0.0
            %cutoff = dyn.object.set %error, %limit, %zero, 1
            %after = dyn.string "after"
            %changed = dyn.object.set %target, %message, %after, 1
            %stack = dyn.string "stack"
            %first = dyn.object.get %target, %stack
            dyn.print(%first)
            %ignored = dyn.string "ignored"
            %later = dyn.object.set %target, %message, %ignored, 1
            %second = dyn.object.get %target, %stack
            dyn.print(%second)
            %override = dyn.string "override"
            %updated = dyn.object.set %target, %stack, %override, 1
            %third = dyn.object.get %target, %stack
            dyn.print(%third)
            return
          }}
        }}"#
    );
    assert_eq!(run_stack_program(&test, &source), test.oracle());
}

#[test]
fn constructor_and_async_frames_match_node() {
    let mut test = Test::new();
    test.input = test.input.with_file_name("_stack").join("frame-kinds.mjs");
    let path = test.input.canonicalize().unwrap();
    let url = url::Url::from_file_path(path).unwrap();
    let source = format!(
        r#"module {{
          func.func @tsjs_main() {{
            %ctor = dyn.stack.site "Example", loc("{url}":3:18) {{constructor_frame}}
            %ancestor = dyn.stack.site "outer", loc("{url}":13:10) {{async_frame}}
            %first = dyn.stack.format_frame %ctor
            %second = dyn.stack.format_frame %ancestor
            %bare = dyn.stack.format_frame %ctor {{bare}}
            dyn.print(%first)
            dyn.print(%second)
            dyn.print(%bare)
            return
          }}
        }}"#
    );
    assert_eq!(run_stack_program(&test, &source), test.oracle());
}

#[test]
fn stack_trimming_compares_closure_instances() {
    let mut test = Test::new();
    test.input = test.input.with_file_name("_stack").join("skip.mjs");
    let path = test.input.canonicalize().unwrap();
    let url = url::Url::from_file_path(path).unwrap();
    let source = format!(
        r#"module {{
          func.func @entry(%self: !dyn.value, %receiver: !dyn.value, %args: !dyn.args,
                           %count: i64, %new_target: !dyn.value) -> !dyn.value {{
            return %self : !dyn.value
          }}
          func.func @capture(%identity: !dyn.value, %skip: !dyn.value) -> !dyn.value {{
            %wrapper = dyn.stack.site "wrapper", loc("{url}":8:42)
            %outer = dyn.stack.enter %wrapper as %identity
            %capture = dyn.stack.site "capture", loc("{url}":4:9)
            %inner = dyn.stack.enter %capture
            %target = dyn.object.new
            %captured = dyn.stack.capture %target through %skip
            dyn.stack.leave %inner
            dyn.stack.leave %outer
            %key = dyn.string "stack"
            %result = dyn.object.get %target, %key
            return %result : !dyn.value
          }}
          func.func @tsjs_main() {{
            %error = dyn.realm.get "Error", 0
            %limit = dyn.string "stackTraceLimit"
            %one = dyn.number 1.0
            %configured = dyn.object.set %error, %limit, %one, 1
            %first = dyn.closure @entry, "wrapper", "function wrapper() {{}}", 1, true () : () -> !dyn.value
            %second = dyn.closure @entry, "wrapper", "function wrapper() {{}}", 1, true () : () -> !dyn.value
            %site = dyn.stack.site "", loc("{url}":12:13)
            %top = dyn.stack.enter %site
            %found = func.call @capture(%first, %first) : (!dyn.value, !dyn.value) -> !dyn.value
            %missing = func.call @capture(%first, %second) : (!dyn.value, !dyn.value) -> !dyn.value
            dyn.stack.leave %top
            dyn.print(%found)
            dyn.print(%missing)
            return
          }}
        }}"#
    );
    assert_eq!(run_stack_program(&test, &source), test.oracle());
}

fn run_stack_program(test: &Test, source: &str) -> Vec<u8> {
    use tsllvm_backend::{CompileOptions, Outputs, compile_timed};

    let options = CompileOptions::default();
    let requirements = compile_timed(
        source,
        options.value_encoding.runtime(),
        &options,
        Outputs {
            object: Some(&test.path("frames.o")),
            ..Default::default()
        },
        None,
    )
    .unwrap();
    link_stack_program(test, requirements.regexp_compiler);
    test.run("frames")
}

fn link_stack_program(test: &Test, needs_regexp: bool) {
    let mut link = Command::new("cc");
    link.current_dir(test.scratch.path())
        .args(["frames.o", "-lm", "-o", "frames"]);
    if needs_regexp {
        let archive = std::env::var_os("TSLLVM_REGEXP_ARCHIVE")
            .map(PathBuf::from)
            .unwrap_or_else(|| {
                Path::new(env!("CARGO_BIN_EXE_tsllvm")).with_file_name("libtsllvm_regexp.a")
            });
        link.arg(archive).args(["-pthread", "-ldl"]);
    }
    checked(link.output().unwrap());
}

#[test]
fn target_controls_and_foreign_object_use_the_runtime_for_that_triple() {
    if !RUNTIME_TARGET.starts_with("x86_64") {
        return;
    }
    let test = Test::new();
    // Use a different triple with an ABI compatible with the installed headers.
    let target = if RUNTIME_TARGET == "x86_64-unknown-linux-gnu" {
        "x86_64-pc-linux-gnu"
    } else {
        "x86_64-unknown-linux-gnu"
    };
    let args = [
        "--emit=llvm-ir,obj",
        "--target",
        target,
        "-Ctarget-cpu=x86-64-v2",
        "-C",
        "target-feature=+sse2",
        "-C",
        "relocation-model=static",
        "-C",
        "code-model=small",
        "-O0",
        "-v",
    ];
    let first = checked(test.build(&args));
    assert!(String::from_utf8_lossy(&first.stderr).contains("compile runtime bitcode"));
    let second = checked(test.build(&args));
    let stderr = String::from_utf8_lossy(&second.stderr);
    assert!(stderr.contains("reuse runtime bitcode"), "{stderr}");
    assert!(!stderr.contains("compile runtime bitcode"), "{stderr}");
    let ir = fs::read_to_string(test.path("driver.ll")).unwrap();
    assert!(ir.contains(&format!("target triple = \"{target}\"")));
    assert!(ir.contains("\"target-cpu\"=\"x86-64-v2\""));
    assert!(ir.contains("\"target-features\"=\"+sse2\""));
    assert!(ir.contains("!\"Code Model\""));
    assert!(test.path("driver.o").is_file());
}

#[test]
fn retained_builds_own_their_directories_and_a_failed_link_preserves_output() {
    let test = Test::new();
    fs::write(test.path("artifact"), b"existing").unwrap();
    fs::create_dir(test.path("snapshots")).unwrap();
    fs::write(test.path("snapshots/program.mlir"), b"unrelated").unwrap();
    let args = [
        "--keep-temps",
        "snapshots",
        "--linker=does-not-exist",
        "-O0",
        "-o",
        "artifact",
    ];
    for _ in 0..2 {
        let result = test.build(&args);
        assert_eq!(result.status.code(), Some(1));
        assert!(String::from_utf8_lossy(&result.stderr).contains("TSL2004"));
    }
    let owned: Vec<_> = fs::read_dir(test.path("snapshots"))
        .unwrap()
        .map(|entry| entry.unwrap().path())
        .filter(|path| path.is_dir())
        .collect();
    assert_eq!(owned.len(), 2);
    for path in owned {
        assert_eq!(
            fs::metadata(&path).unwrap().permissions().mode() & 0o777,
            0o700
        );
        assert!(path.join("program.mlir").is_file());
        assert!(path.join("program.o").is_file());
    }
    assert_eq!(fs::read(test.path("artifact")).unwrap(), b"existing");
    assert_eq!(
        fs::read(test.path("snapshots/program.mlir")).unwrap(),
        b"unrelated"
    );
}

#[test]
fn rejects_clang_version_mismatch_before_compiling_runtime() {
    let test = Test::new();
    let clang = test.path("fake-clang");
    fs::write(&clang, "#!/bin/sh\necho 'clang version 22.0.0'\n").unwrap();
    fs::set_permissions(&clang, fs::Permissions::from_mode(0o700)).unwrap();
    let result = test
        .command()
        .env("TSLLVM_CLANG", clang)
        .args(["build", "--kind=obj", "--sysroot=/"])
        .arg(&test.input)
        .output()
        .unwrap();
    assert_eq!(result.status.code(), Some(1));
    let stderr = String::from_utf8_lossy(&result.stderr);
    assert!(
        stderr.contains("TSL2002")
            && stderr.contains("expected Clang 23")
            && stderr.contains("clang version 22.0.0"),
        "{stderr}"
    );
}

#[test]
fn build_and_run_agree_on_usage_and_input_failures() {
    let test = Test::new();
    for command in ["build", "run"] {
        let help = checked(test.command().args([command, "--help"]).output().unwrap());
        assert!(String::from_utf8_lossy(&help.stdout).contains(command));
        for (args, code) in [
            (["--keep-temps", "--script"], "TSL0001"),
            (["-O0", "absent.js"], "TSL0002"),
        ] {
            let result = test.command().arg(command).args(args).output().unwrap();
            assert_eq!(result.status.code(), Some(2));
            assert!(String::from_utf8_lossy(&result.stderr).contains(code));
        }
    }
    let result = checked(
        test.command()
            .args(["run", "-O0", "-Cvalue-encoding=jsc", "--"])
            .arg(&test.input)
            .arg("--help")
            .output()
            .unwrap(),
    );
    assert_eq!(result.stdout, test.oracle());
}

#[test]
fn value_abi_rejects_a_32_bit_pointer_target() {
    let test = Test::new();
    let clang = std::env::var_os("TSLLVM_CLANG").unwrap_or_else(|| "clang-23".into());
    let header = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../runtime/tsllvm_value.h");
    let compile = |target: &str| {
        Command::new(&clang)
            .current_dir(test.scratch.path())
            .args(["-ffreestanding", "-fsyntax-only", "-x", "c"])
            .arg(format!("--target={target}"))
            .arg(&header)
            .output()
            .unwrap()
    };
    checked(compile(RUNTIME_TARGET));
    let incompatible = compile("i386-linux-gnu");
    assert!(!incompatible.status.success());
    assert!(
        String::from_utf8_lossy(&incompatible.stderr)
            .contains("tsllvm requires a 64-bit integral pointer ABI")
    );
}

#[test]
fn cross_compiles_an_aarch64_object_with_target_libc_headers() {
    let Ok(root) = std::env::var("TSLLVM_TEST_AARCH64_SYSROOT") else {
        return;
    };
    let test = Test::new();
    checked(test.build(&[
        "--kind=obj",
        "--target=aarch64-linux-gnu",
        "--sysroot",
        &root,
        "-Ctarget-cpu=neoverse-v2",
        "-Cvalue-encoding=jsc",
        "--linker=unused",
        "-o",
        "aarch64.o",
    ]));
    let header = test.tool("readelf", &["-h", "aarch64.o"]).stdout;
    assert!(String::from_utf8(header).unwrap().contains("AArch64"));
    let mut command = test.build_command(&[
        "--target=aarch64-linux-gnu",
        "--sysroot",
        &root,
        "--linker=aarch64-linux-gnu-gcc",
        "--link-arg=--sysroot=/",
        "--static",
        "--dynamic",
        "-O0",
        "-o",
        "aarch64-exe",
    ]);
    if let Some(archive) = std::env::var_os("TSLLVM_TEST_AARCH64_REGEXP_ARCHIVE") {
        command.env("TSLLVM_REGEXP_ARCHIVE", archive);
    }
    checked(command.output().unwrap());
    let header = test.tool("readelf", &["-h", "aarch64-exe"]).stdout;
    assert!(String::from_utf8_lossy(&header).contains("AArch64"));
    let header = test.tool("readelf", &["-l", "aarch64-exe"]).stdout;
    assert!(String::from_utf8_lossy(&header).contains("INTERP"));
}

#[test]
fn native_link_inputs_static_pie_and_section_gc() {
    let test = Test::new();
    fs::write(
        test.path("native.c"),
        r#"
#include <stdio.h>
void native_anchor(void) {}
const char native_unused[16384] = { 1 };
__attribute__((constructor)) static void init(void) {
  puts("C constructor");
}
"#,
    )
    .unwrap();
    let expected = [b"C constructor\n".as_slice(), &test.oracle()].concat();
    test.tool(
        "cc",
        &[
            "-fPIC",
            "-ffunction-sections",
            "-fdata-sections",
            "-c",
            "native.c",
        ],
    );
    test.tool("ar", &["rcs", "libnative.a", "native.o"]);
    test.tool("cc", &["-shared", "native.o", "-o", "libnative.so"]);

    checked(test.build(&[
        "--linker=cc",
        "--link-arg=native.o",
        "--no-pie",
        "-o",
        "full",
    ]));
    checked(test.build(&[
        "--linker=cc",
        "--link-arg=native.o",
        "--no-pie",
        "--gc-sections",
        "-o",
        "gc",
    ]));
    assert_eq!(test.run("full"), expected);
    assert_eq!(test.run("gc"), expected);
    assert!(
        fs::metadata(test.path("gc")).unwrap().len() + 8192
            < fs::metadata(test.path("full")).unwrap().len()
    );

    checked(test.build(&[
        "--linker=cc",
        "-L.",
        "-Xlinker",
        "-u",
        "-Xlinker",
        "native_anchor",
        "-lstatic=native",
        "--static",
        "--pie",
        "--strip",
        "-o",
        "static",
    ]));
    let headers = test.tool("readelf", &["-h", "-l", "-S", "static"]).stdout;
    let headers = String::from_utf8(headers).unwrap();
    assert!(headers.contains("DYN"));
    assert!(!headers.contains("INTERP"));
    assert!(!headers.contains(".symtab"));
    assert_eq!(test.run("static"), expected);

    checked(test.build(&[
        "--linker=cc",
        "-L.",
        "--link-arg=-Wl,--no-as-needed,-rpath,$ORIGIN",
        "-ldylib=native",
        "-o",
        "shared",
    ]));
    let dynamic = test.tool("readelf", &["-d", "shared"]).stdout;
    assert!(String::from_utf8(dynamic).unwrap().contains("libnative.so"));
    assert_eq!(test.run("shared"), expected);
}

#[test]
fn standalone_regexp_runs_direct_and_computed_calls_without_shared_libraries() {
    let mut test = Test::new();
    let fixtures = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../tests/e2e/regexp");
    for (fixture, mode) in [
        ("regexp-shared-matcher.js", "--static"),
        ("regexp-computed.js", "--no-pie"),
    ] {
        test.input = fixtures.join(fixture);
        checked(test.build(&["-O2", mode, "--strip", "-o", "standalone"]));
        let dynamic = test.tool("readelf", &["-d", "standalone"]).stdout;
        let dynamic = String::from_utf8(dynamic).unwrap();
        assert!(
            !dynamic.contains("libtsllvm")
                && !dynamic.contains("libLLVM")
                && !dynamic.contains("libMLIR")
                && !dynamic.contains("RUNPATH"),
            "{dynamic}"
        );
        if mode == "--static" {
            assert!(!dynamic.contains("NEEDED"), "{dynamic}");
        }
        assert_eq!(test.run("standalone"), test.oracle());
    }
}

#[test]
fn standalone_regexp_archive_is_pruned_without_reachable_regexps() {
    let mut test = Test::new();
    test.input = test.path("dead-regexp.js");
    fs::write(
        &test.input,
        r#"if (false) new RegExp("a".repeat(2)); console.log(42);"#,
    )
    .unwrap();
    let literal = test.path("literal-regexp.js");
    fs::write(
        &literal,
        r#"const match = /(?<word>a+)b/.exec("aab"); console.log(match.groups.word.length);"#,
    )
    .unwrap();
    let wrapped =
        Path::new(env!("CARGO_MANIFEST_DIR")).join("../../tests/e2e/console/realm-console-link.js");
    for fixture in [test.input.clone(), literal, wrapped] {
        test.input = fixture;
        for opt in ["-O0", "-O2"] {
            let link = checked(test.build(&[opt, "-v", "-o", "dead"]));
            assert!(!String::from_utf8_lossy(&link.stderr).contains("libtsllvm_regexp.a"));
            let symbols = test.tool("nm", &["dead"]).stdout;
            let symbols = String::from_utf8(symbols).unwrap();
            assert!(!symbols.contains("tsllvm_regexp_compile_native"));
            assert!(!symbols.contains("tsllvm_regexp_emit_native"));
            assert_eq!(test.run("dead"), test.oracle());
        }
    }
}

#[test]
fn cross_compiles_and_runs_a_static_aarch64_regexp() {
    let (Ok(root), Ok(archive)) = (
        std::env::var("TSLLVM_TEST_AARCH64_SYSROOT"),
        std::env::var("TSLLVM_TEST_AARCH64_REGEXP_ARCHIVE"),
    ) else {
        return;
    };
    let mut test = Test::new();
    test.input = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("../../tests/e2e/regexp/regexp-shared-matcher.js");
    let mut command = test.command();
    command
        .env("TSLLVM_REGEXP_ARCHIVE", archive)
        .arg("build")
        .arg(&test.input);
    if root == "/usr/aarch64-linux-gnu" {
        // Ubuntu's cross glibc link scripts name libraries under /usr.
        command.arg("--link-arg=--sysroot=/");
    }
    checked(
        command
            .args([
                "--target=aarch64-linux-gnu",
                "--sysroot",
                &root,
                "--linker=aarch64-linux-gnu-gcc",
                "--static",
                "-O2",
                "-Cvalue-encoding=jsc",
                "-o",
                "aarch64",
            ])
            .output()
            .unwrap(),
    );
    let headers = test.tool("readelf", &["-h", "-l", "-d", "aarch64"]).stdout;
    let headers = String::from_utf8(headers).unwrap();
    assert!(
        headers.contains("AArch64") && !headers.contains("INTERP") && !headers.contains("NEEDED")
    );
    assert_eq!(
        test.tool("qemu-aarch64", &["./aarch64"]).stdout,
        test.oracle()
    );
}

#[test]
fn builds_and_runs_a_static_musl_regexp() {
    let (Ok(root), Ok(archive)) = (
        std::env::var("TSLLVM_TEST_MUSL_SYSROOT"),
        std::env::var("TSLLVM_TEST_MUSL_REGEXP_ARCHIVE"),
    ) else {
        return;
    };
    let mut test = Test::new();
    test.input =
        Path::new(env!("CARGO_MANIFEST_DIR")).join("../../tests/e2e/regexp/regexp-computed.js");
    checked(
        test.command()
            .env("TSLLVM_REGEXP_ARCHIVE", archive)
            .arg("build")
            .arg(&test.input)
            .args([
                "--target=x86_64-unknown-linux-musl",
                "--sysroot",
                &root,
                "--linker=musl-gcc",
                "--static",
                "-O2",
                "-o",
                "musl",
            ])
            .output()
            .unwrap(),
    );
    let headers = test.tool("readelf", &["-l", "-d", "musl"]).stdout;
    let headers = String::from_utf8(headers).unwrap();
    assert!(!headers.contains("INTERP") && !headers.contains("NEEDED"));
    assert_eq!(test.run("musl"), test.oracle());
}

#[test]
fn console_writes_in_order_and_defers_count_reset_warnings() {
    let mut test = Test::new();
    test.input = test.path("console-order.js");
    fs::write(
        &test.input,
        r#"
console.log("before");
console.count(7);
console.countReset(7);
console.error("error");
console.group();
console.count(7);
console.warn("warning");
console.countReset("absent");
console.groupEnd();
console.countReset("7");
console.count(7);
console.log("after");
console.group();
"#,
    )
    .unwrap();
    checked(test.build(&["-o", "console-order"]));

    let capture = |mut command: Command, name| {
        let path = test.path(name);
        let stream = fs::File::create(&path).unwrap();
        let mut child = command
            .env_remove("NODE_OPTIONS")
            .env_remove("NODE_NO_WARNINGS")
            .env_remove("FORCE_COLOR")
            .env("NO_COLOR", "1")
            .stdout(Stdio::from(stream.try_clone().unwrap()))
            .stderr(Stdio::from(stream))
            .spawn()
            .unwrap();
        let pid = child.id();
        assert!(child.wait().unwrap().success());
        // The PID is the only process-specific part of these warnings.
        fs::read_to_string(path)
            .unwrap()
            .replace(&format!("(node:{pid})"), "(node:PID)")
    };
    let mut node = Command::new("node");
    node.arg(&test.input);
    let want = capture(node, "node-out");
    assert!(want.contains("after\n  (node:PID) Warning: Count for '7' does not exist"));
    assert_eq!(
        capture(Command::new(test.path("console-order")), "tsllvm-out"),
        want,
    );
}

#[test]
fn function_constructor_host_policy_preserves_argument_coercion() {
    let mut test = Test::new();
    test.input = test.path("host-policy.js");
    fs::write(
        &test.input,
        r#"
function code() {
  return { toString() { console.log("coerced"); return "return 1"; } };
}
const Generator = (function* () {}).constructor;
const Async = (async function () {}).constructor;
const AsyncGenerator = (async function* () {}).constructor;
for (const Compile of [Function, Generator, Async, AsyncGenerator]) {
  try {
    new Compile(code(), code());
  } catch (error) {
    console.log(error instanceof EvalError, error.name, error.message);
  }
}"#,
    )
    .unwrap();

    let oracle = checked(
        Command::new("node")
            .arg("--disallow-code-generation-from-strings")
            .arg(&test.input)
            .output()
            .unwrap(),
    );
    checked(test.build(&["-O0", "-o", "host-policy"]));
    assert_eq!(test.run("host-policy"), oracle.stdout);
}

#[test]
fn dynamic_functions_share_script_slots() {
    let mut test = Test::new();
    test.input = test.path("script-slots.js");
    fs::write(
        &test.input,
        r#"
const Compile = globalThis["Function"];
var count = 10;
try {
  Compile("return lexical")();
} catch (error) {
  console.log(error instanceof ReferenceError, error.message);
}
try {
  Compile("lexical = 0")();
} catch (error) {
  console.log(error instanceof ReferenceError, error.message);
}
let lexical = 20;
function replaceable() { return 1; }
const update = Compile("count += 1; lexical += 1; replaceable = () => 2");
update();
console.log(count, lexical, replaceable(), Compile("return lexical")());
"#,
    )
    .unwrap();

    let oracle = checked(
        Command::new("node")
            .args(["--input-type=commonjs", "-e"])
            .arg(fs::read_to_string(&test.input).unwrap())
            .output()
            .unwrap(),
    );
    checked(test.build(&["--script", "-O0", "-o", "script-slots"]));
    assert_eq!(test.run("script-slots"), oracle.stdout);
}

#[test]
fn eval_host_policy_preserves_non_strings() {
    let mut test = Test::new();
    test.input = test.path("eval-host-policy.js");
    fs::write(
        &test.input,
        r#"
function check(source) {
  try {
    console.log(eval(source) === source, (0, eval)(source) === source);
  } catch (error) {
    console.log(error instanceof EvalError, error.name, error.message);
  }
}
check(17);
check({ toString() { throw new Error("must not coerce"); } });
check("let value = 1;");
"#,
    )
    .unwrap();
    let source = fs::read_to_string(&test.input).unwrap();
    let (setup, dynamic) = source.split_once("check(17);").unwrap();
    let (non_strings, strings) = dynamic.split_once("check(\"let value = 1;\");").unwrap();
    let mut oracle = checked(
        Command::new("node")
            .args(["-e", &format!("{setup}check(17);{non_strings}")])
            .output()
            .unwrap(),
    )
    .stdout;
    oracle.extend(
        checked(
            Command::new("node")
                .args([
                    "--disallow-code-generation-from-strings",
                    "-e",
                    &format!("{setup}check(\"let value = 1;\");{strings}"),
                ])
                .output()
                .unwrap(),
        )
        .stdout,
    );
    checked(test.build(&["-O0", "-o", "eval-host-policy"]));
    assert_eq!(test.run("eval-host-policy"), oracle);
}

#[test]
fn eval_reuses_script_global_properties() {
    let mut test = Test::new();
    test.input = test.path("eval-script-globals.js");
    let script = include_str!("../../../tests/e2e/eval/_script/globals.js");
    fs::write(&test.input, script).unwrap();
    let oracle = checked(Command::new("node").args(["-e", script]).output().unwrap());
    checked(test.build(&["--script", "-O0", "-o", "eval-script-globals"]));
    assert_eq!(test.run("eval-script-globals"), oracle.stdout);
}

#[test]
fn c_consumer_links_static_and_shared_libraries_with_the_generated_header() {
    let mut test = Test::new();
    test.input =
        Path::new(env!("CARGO_MANIFEST_DIR")).join("../../tests/e2e/tooling/c-library/library.mts");
    let oracle = checked(
        Command::new("node")
            .arg(test.input.with_file_name("main.mts"))
            .output()
            .unwrap(),
    )
    .stdout;
    fs::copy(
        test.input.with_file_name("consumer.c"),
        test.path("consumer.c"),
    )
    .unwrap();
    for (kind, library) in [("staticlib", "libnumbers.a"), ("dylib", "libnumbers.so")] {
        let mut args = vec!["--kind", kind, "-o", library, "--print=size", "-O0"];
        if kind == "staticlib" {
            args.extend(["--archiver", "ar"]);
        }
        checked(test.build(&args));
        test.tool(
            "cc",
            &[
                "consumer.c",
                library,
                "-Wl,-rpath,$ORIGIN",
                "-lm",
                "-o",
                "consumer",
            ],
        );
        assert_eq!(test.run("consumer"), oracle);
    }
}
