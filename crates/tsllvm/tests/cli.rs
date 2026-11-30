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
