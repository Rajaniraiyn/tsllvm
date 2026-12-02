use std::path::Path;
use tsllvm_frontend::{ParseMode, check};

fn script(src: &str) -> bool {
    check(Path::new("t.js"), src, ParseMode::default()).ok
}

#[test]
fn valid_script_parses() {
    assert!(script("let x = 1 + 2; function f(a, b) { return a ?? b; }"));
}

#[test]
fn syntax_error_is_reported() {
    let o = check(Path::new("t.js"), "let = ;", ParseMode::default());
    assert!(!o.ok);
    assert!(!o.errors.is_empty());
}

#[test]
fn early_error_duplicate_lexical() {
    // Early error (ECMA-262 14.2.1): duplicate lexical declarations.
    assert!(!script("let a; let a;"));
}

#[test]
fn strict_mode_rejects_with() {
    assert!(script("with ({}) {}"));
    let strict = ParseMode {
        strict: true,
        ..Default::default()
    };
    assert!(!check(Path::new("t.js"), "with ({}) {}", strict).ok);
}

#[test]
fn module_goal() {
    let module = ParseMode {
        module: true,
        ..Default::default()
    };
    assert!(check(Path::new("t.mjs"), "export const a = await 1;", module).ok);
    assert!(!script("export const a = 1;"));
}

#[test]
fn typescript_parses() {
    let o = check(
        Path::new("t.ts"),
        "interface P { x: number }\nconst p: P = { x: 1 };\nexport function f<T>(v: T): T { return v; }",
        ParseMode {
            module: true,
            ..Default::default()
        },
    );
    assert!(o.ok, "{:?}", o.errors);
}

#[test]
fn invalid_regexp_is_early_error() {
    assert!(!script("/(?<n>a)(?<n>b)/;"));
    assert!(!script("/a/gg;"));
}
