use std::path::Path;

fn compile(src: &str) -> Result<String, Vec<String>> {
    tsllvm::compile_to_mlir(Path::new("t.js"), src)
}

#[test]
fn e2e_fixtures_lower() {
    let dir = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../tests/e2e");
    for entry in std::fs::read_dir(dir).unwrap() {
        let path = entry.unwrap().path();
        if path.extension().is_some_and(|e| e == "js") {
            let src = std::fs::read_to_string(&path).unwrap();
            if let Err(e) = tsllvm::compile_to_mlir(&path, &src) {
                panic!("{}: {e:?}", path.display());
            }
        }
    }
}

#[test]
fn emits_main_and_functions() {
    let m = compile("function f(a) { return a + 1; } console.log(f(2));").unwrap();
    assert!(m.contains("func.func @tsjs_main()"), "{m}");
    assert!(m.contains("func.call @tsjs_f_"), "{m}");
    assert!(m.contains("dyn.binary \"add\""), "{m}");
    assert!(m.contains("dyn.print("), "{m}");
}

#[test]
fn tdz_check_only_when_needed() {
    let m = compile("function g() { let a = 1; return a; }").unwrap();
    assert!(!m.contains("check_init"), "{m}");
    let m = compile("function g() { let a = a; }").unwrap();
    assert!(m.contains("check_init"), "{m}");
}

#[test]
fn unsupported_is_reported_with_location() {
    let e = compile("let o = {};").unwrap_err();
    assert!(
        e[0].starts_with("t.js:1:9: not supported yet: object literals"),
        "{e:?}"
    );
    let e = compile("function outer() { let x = 1; function inner() { return x; } }").unwrap_err();
    assert!(e[0].contains("closures"), "{e:?}");
}

#[test]
fn syntax_errors_fail() {
    assert!(compile("let = ;").is_err());
}
