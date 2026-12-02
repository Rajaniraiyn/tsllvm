use std::{fs, process::Command};

#[test]
fn check_reports_frontend_errors_without_writing_an_artifact() {
    let dir = std::env::temp_dir().join(format!("tsllvm-check-test-{}", std::process::id()));
    fs::create_dir_all(&dir).unwrap();
    let source = dir.join("input.mjs");
    fs::write(&source, "export const value = 42;").unwrap();
    let check = || {
        Command::new(env!("CARGO_BIN_EXE_tsllvm"))
            .current_dir(&dir)
            .args(["check", "input.mjs"])
            .output()
            .unwrap()
    };
    let success = check();
    let produced = fs::read_dir(&dir).unwrap().count();
    fs::write(&source, "import './missing.mjs';").unwrap();
    let failure = check();
    fs::remove_dir_all(&dir).unwrap();
    assert!(success.status.success(), "{:?}", success.stderr);
    assert!(success.stdout.is_empty());
    assert_eq!(produced, 1);
    assert_eq!(failure.status.code(), Some(1));
    assert!(String::from_utf8_lossy(&failure.stderr).contains("missing.mjs"));
}

#[cfg(unix)]
#[test]
fn bash_completion_respects_the_selected_command() {
    let script = Command::new(env!("CARGO_BIN_EXE_tsllvm"))
        .args(["completions", "bash"])
        .output()
        .unwrap();
    assert!(script.status.success());
    let script = String::from_utf8(script.stdout).unwrap();
    for (command, prefix, expected) in [
        ("build", "--tar", "--target\n"),
        ("run", "--emit", ""),
        ("completions", "zs", "zsh\n"),
    ] {
        let output = Command::new("bash")
            .args([
                "-c",
                &format!(
                    "{script}\nCOMP_WORDS=(tsllvm \"$1\" \"$2\"); COMP_CWORD=2; \
                     _tsllvm; for candidate in \"${{COMPREPLY[@]}}\"; do printf '%s\\n' \"$candidate\"; done"
                ),
                "completion",
                command,
                prefix,
            ])
            .output()
            .unwrap();
        assert!(output.status.success(), "{:?}", output.stderr);
        assert_eq!(output.stdout, expected.as_bytes());
    }
}

#[test]
fn uncaught_primitive_reports_value_on_stderr() {
    use std::process::Command;
    use tsllvm::driver::{BuildOptions, Scratch, build};

    let scratch = Scratch::new().unwrap();
    let input = scratch.path().join("uncaught.cjs");
    let output = scratch.path().join("uncaught");
    let source = "try { throw 1; } finally { console.log('before exit'); }";
    std::fs::write(&input, source).unwrap();
    build(&input, Some(&output), &BuildOptions::default()).unwrap();
    let result = Command::new(output).output().unwrap();
    assert_eq!(result.status.code(), Some(1));
    assert_eq!(result.stdout, b"before exit\n");
    let path = input.canonicalize().unwrap();
    let expected = format!(
        "\n{}:1\n{source}\n      ^\n1\n\
         (Use `node --trace-uncaught ...` to show where the exception was thrown)\n\n\
         Node.js v26.13.1\n",
        path.display()
    );
    assert_eq!(result.stderr, expected.as_bytes());
}

fn tsllvm(args: &str) -> std::process::Output {
    Command::new(env!("CARGO_BIN_EXE_tsllvm"))
        .args(args.split_whitespace())
        .env("COLUMNS", "100")
        .env("NO_COLOR", "1")
        .output()
        .unwrap()
}

/// Regenerate a snapshot with `COLUMNS=100 tsllvm <command> --help > tests/help/<command>.txt`.
#[test]
fn help_matches_snapshots() {
    for command in [
        "",
        "build",
        "run",
        "check",
        "parse",
        "emit-mlir",
        "completions",
    ] {
        let help = tsllvm(&format!("{command} --help"));
        assert!(help.status.success(), "{command}");
        let name = if command.is_empty() {
            "tsllvm"
        } else {
            command
        };
        let snapshot = format!("{}/tests/help/{name}.txt", env!("CARGO_MANIFEST_DIR"));
        let expected = fs::read_to_string(&snapshot).unwrap();
        assert_eq!(
            String::from_utf8(help.stdout).unwrap(),
            expected,
            "{snapshot}"
        );
    }
}

#[test]
fn planned_options_name_their_tracking_issue() {
    for (args, flag, issue) in [
        ("build --lto=thin in.js", "--lto", 726),
        ("run --lto full in.js", "--lto", 726),
        ("build -C llvm-facts=check in.js", "-C llvm-facts", 722),
        ("run -Cmem-facts=check in.js", "-C mem-facts", 717),
        ("build -C memory=static in.js", "-C memory", 717),
        ("build -C alloc=arena in.js", "-C alloc", 754),
        ("build -C throw=abort in.js", "-C throw", 754),
    ] {
        let result = tsllvm(args);
        assert_eq!(result.status.code(), Some(2), "{args}");
        let message =
            format!("error: {flag} is planned but not implemented yet (tracked in #{issue})\n");
        assert_eq!(String::from_utf8_lossy(&result.stderr), message);
    }
    // Planned values are typed, so an unknown one is an ordinary usage error.
    let result = tsllvm("build -C memory=bogus in.js");
    assert_eq!(result.status.code(), Some(2));
    assert!(String::from_utf8_lossy(&result.stderr).contains("-C memory expects trace or static"));
}

#[test]
fn switches_refuse_an_attached_word() {
    for args in [
        "build --strip=x in.js",
        "run --static=x in.js",
        "build --no-pie=x in.js",
        "parse --module=x in.js",
    ] {
        let result = tsllvm(args);
        assert_eq!(result.status.code(), Some(2), "{args}");
        let stderr = String::from_utf8_lossy(&result.stderr);
        assert!(stderr.starts_with("error[TSL0001]"), "{args}: {stderr}");
    }
}

/// `-g` is `-C debuginfo=2`, so whichever of them comes last decides.
#[test]
fn the_last_debug_info_option_wins() {
    let dir = std::env::temp_dir().join(format!("tsllvm-debuginfo-test-{}", std::process::id()));
    fs::create_dir_all(&dir).unwrap();
    fs::write(dir.join("in.mjs"), "console.log(1);").unwrap();
    let debug_info = |args: &[&str]| {
        let output = Command::new(env!("CARGO_BIN_EXE_tsllvm"))
            .current_dir(&dir)
            .args(["build", "in.mjs", "-O0", "--emit=llvm-ir", "-o", "-"])
            .args(args)
            .output()
            .unwrap();
        assert!(output.status.success(), "{args:?}: {:?}", output.stderr);
        String::from_utf8_lossy(&output.stdout).contains("!DICompileUnit")
    };
    let cases: [(&[&str], bool); 3] = [
        (&["-g", "-C", "debuginfo=0"], false),
        (&["-C", "debuginfo=0", "-g"], true),
        (&["-Cdebuginfo=2", "-Cdebuginfo=0"], false),
    ];
    let results: Vec<_> = cases.iter().map(|(args, _)| debug_info(args)).collect();
    fs::remove_dir_all(&dir).unwrap();
    for ((args, expected), result) in cases.iter().zip(results) {
        assert_eq!(result, *expected, "{args:?}");
    }
}
