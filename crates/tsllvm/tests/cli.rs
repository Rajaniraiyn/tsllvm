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
