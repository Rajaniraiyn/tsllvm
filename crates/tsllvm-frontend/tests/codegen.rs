use std::path::Path;

fn compile(src: &str) -> Result<String, Vec<String>> {
    tsllvm_frontend::compile_to_mlir(Path::new("t.js"), src)
}

#[test]
fn e2e_fixtures_lower() {
    let dir = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../tests/e2e");
    fn lower(dir: &Path) -> usize {
        let paths: Vec<_> = std::fs::read_dir(dir)
            .unwrap()
            .map(|entry| entry.unwrap().path())
            .collect();
        // The differential runner builds package fixtures from their main entry.
        if paths.iter().any(|path| {
            path.is_file()
                && matches!(
                    path.file_name().and_then(|name| name.to_str()),
                    Some("main.js" | "main.mjs" | "main.cjs" | "main.ts" | "main.mts" | "main.cts")
                )
        }) {
            return 0;
        }
        let mut checked = 0;
        for path in paths {
            if path.is_dir() && !path.file_name().unwrap().to_string_lossy().starts_with('_') {
                checked += lower(&path);
            } else if path.is_file() && path.extension().is_some_and(|ext| ext == "js") {
                let src = std::fs::read_to_string(&path).unwrap();
                let lowered = if src.lines().any(|line| line == "// difftest: script") {
                    tsllvm_frontend::compile_script_to_mlir(&path, &src, false)
                } else {
                    tsllvm_frontend::compile_to_mlir(&path, &src)
                };
                if let Err(e) = lowered {
                    panic!("{}: {e:?}", path.display());
                }
                checked += 1;
            }
        }
        checked
    }
    assert!(lower(&dir) > 0);
}

#[test]
fn emits_main_and_functions() {
    let m = compile("function f(a) { return a + 1; } console.log(f(2));").unwrap();
    assert!(m.contains("func.func @tsjs_main()"), "{m}");
    assert!(m.contains("func.call @tsjs_f_"), "{m}");
    assert!(m.contains("dyn.binary add "), "{m}");
    assert!(m.contains("dyn.print("), "{m}");
}

#[test]
fn emits_source_call_scopes_for_stack_capture() {
    let source = r#"function leaf(target) { /* 😺 */ Error.captureStackTrace(target); }
        const target = {};
        leaf(target);
        target.stack;"#;
    let mlir = compile(source).unwrap();
    assert_eq!(mlir.matches("dyn.stack.enter ").count(), 4, "{mlir}");
    assert_eq!(mlir.matches("dyn.stack.leave ").count(), 4, "{mlir}");
    assert!(
        mlir.contains(
            r#"dyn.stack.site "leaf", loc("t.js":1:42) {utf16_column = 40 : i32, utf16_position = 39 : i32, enclosing_line = 1 : i32, enclosing_column = 1 : i32}"#
        ),
        "{mlir}"
    );

    let unread = compile("try { throw new Error('x'); } catch (e) { e.message; }").unwrap();
    assert!(!unread.contains("dyn.stack.enter "), "{unread}");
}

#[test]
fn emits_direct_eval_stack_positions_from_original_source() {
    let source = include_str!("../../../tests/e2e/control/error-stack-eval.cjs");
    let mlir = compile(source).unwrap();
    assert!(
        mlir.lines().any(|line| {
            line.contains("dyn.stack.site \"leaf\"")
                && line.contains("utf16_column = 35 : i32")
                && line.contains("utf16_position = 34 : i32")
                && line.contains("eval_frame")
        }),
        "{mlir}"
    );
}

#[test]
fn eval_finally_keeps_the_pending_throw_site() {
    let source = include_str!("../../../tests/e2e/control/exception-uncaught-eval-finally.cjs");
    let mlir = compile(source).unwrap();
    assert!(mlir.contains("dyn.exception_site"), "{mlir}");
    assert!(mlir.contains("dyn.resume_raise "), "{mlir}");
}

#[test]
fn emits_nullish_tests_for_coalescing() {
    let m = compile("function f(x) { return x ?? (x ??= 2); }").unwrap();
    assert_eq!(m.matches("dyn.is_nullish ").count(), 2, "{m}");
}

#[test]
fn lexical_reads_record_tdz_contract() {
    let m = compile("function g() { let a = 1; return a; }").unwrap();

    assert!(m.contains("check_init"), "{m}");
}

#[test]
fn unsupported_is_reported_with_location() {
    let errors = compile("console.trace(0);").unwrap_err();
    assert!(errors[0].starts_with("t.js:1:"), "{errors:?}");
    for (source, construct) in [
        ("WebAssembly.validate();", "the global `WebAssembly`"),
        (
            "globalThis.marker = 1; typeof WebAssembly;",
            "the global `WebAssembly`",
        ),
        (
            "function f() { console.log('%o', arguments); } f();",
            "hidden arguments properties",
        ),
        ("console.trace('message');", "console.trace"),
        ("console.log(process.stdin);", "process.stdin"),
        ("console.time();", "console.time"),
        ("console.timeLog();", "console.timeLog"),
        ("console.timeEnd();", "console.timeEnd"),
    ] {
        let errors = compile(source).unwrap_err();
        assert!(errors[0].contains(construct), "{errors:?}");
    }
}

#[test]
fn bigint_locale_methods_use_ordinary_lookup() {
    for source in [
        "const local = BigInt.asIntN(32, -9n); local.toLocaleString();",
        "const base = BigInt.prototype; base['toLocaleString']();",
        "const convert = globalThis.BigInt; convert(1).toLocaleString();",
        "Object(1n).toLocaleString();",
    ] {
        let mlir = compile(source).unwrap();
        assert!(mlir.contains("dyn.string \"toLocaleString\""), "{mlir}");
    }
}

#[test]
fn diagnostics_use_the_original_source_for_static_eval_and_syntax_errors() {
    let source = "// UTF-8: α\r\n\tconsole.log(eval('WebAssembly.validate()'));";
    let errors = compile(source).unwrap_err();
    assert!(
        errors[0].starts_with("t.js:2:14: error[TSL1002]:"),
        "{errors:?}"
    );
    assert!(
        errors[0]
            .ends_with("\n  \tconsole.log(eval('WebAssembly.validate()'));\n  \t            ^"),
        "{errors:?}"
    );

    let source = "let x;\u{2028}const = 0";
    let errors = compile(source).unwrap_err();
    assert!(
        errors[0].starts_with("t.js:2:7: error[TSL1001]:"),
        "{errors:?}"
    );
    assert!(
        errors[0].ends_with("\n  const = 0\n        ^"),
        "{errors:?}"
    );
}

#[test]
fn syntax_errors_fail() {
    assert!(compile("let = ;").is_err());
}

#[test]
fn host_globals_are_not_reported_missing() {
    assert!(
        compile("console.log(typeof Promise);")
            .unwrap()
            .contains("dyn.async.install")
    );
    assert!(
        compile("console.log(Math);")
            .unwrap()
            .contains("dyn.realm.get \"Math\"")
    );
    assert!(
        compile("console.log(typeof (notAGlobal));")
            .unwrap()
            .contains("\"undefined\"")
    );
}

#[test]
fn overloads_and_redeclarations() {
    let m = tsllvm_frontend::compile_to_mlir(
        Path::new("t.ts"),
        "function f(x: number): number;\nfunction f(x: any) { return x; }\nconsole.log(f(1));",
    )
    .unwrap();
    assert_eq!(m.matches("func.func @tsjs_f_").count(), 1, "{m}");
    let m = compile("function g() { return 1; } function g() { return 2; } g();").unwrap();
    assert_eq!(m.matches("func.func @tsjs_g_0(").count(), 1, "{m}");
    assert!(m.contains("_shadowed"), "{m}");
}

#[test]
fn labeled_if_is_a_break_target() {
    assert!(compile("done: if (true) { break done; } console.log(1);").is_ok());
}

#[test]
fn closures_emit_binding_references_and_ordinary_argument_contracts() {
    let m = compile("function f(p) { const k = 2; let n = 0; return () => ++n + p + k; }").unwrap();
    assert_eq!(m.matches(" = dyn.cell ").count(), 3, "{m}");
    assert!(m.contains(": (!dyn.ref, !dyn.ref, !dyn.ref)"), "{m}");
    assert!(m.contains("%arg0: !dyn.value {dyn.ordinary}"), "{m}");
}

fn tracks_stack_sites(source: &str) -> bool {
    compile(source)
        .unwrap_or_else(|errors| panic!("{source}: {errors:?}"))
        .contains("dyn.stack.site")
}

#[test]
fn printing_a_builtin_error_emits_stack_sites_along_value_flow() {
    assert!(tracks_stack_sites(
        "function pass(a) { try { return a; } finally {} }
         function print(a) { console.log(a); }
         try { missing; } catch (e) { print(pass(e)); }",
    ));
    assert!(!tracks_stack_sites(
        "try { throw 1; } catch (e) { console.log(e); }"
    ));
    assert!(!tracks_stack_sites(
        "try { missing; } catch (e) { console.log(typeof e); }"
    ));
}

#[test]
fn error_flow_distinguishes_private_fields_and_straight_line_stores() {
    for source in [
        "const a = {x: new Error()}; const b = {x: 1}; console.log(b.x);",
        "let x = new Error(); x = 1; console.log(x);",
        "const a = {get x() { return new Error(); }};
         const b = {x: () => 1}; console.log(b.x());",
    ] {
        assert!(!tracks_stack_sites(source), "{source}");
    }

    for source in [
        "const a = {x: new Error()}; console.log(a.x);",
        "const a = {x: () => new Error()}; console.log(a.x());",
        "const a = {x: 1}; const alias = a; alias.x = new Error(); console.log(a.x);",
        "function f(set) { let x = new Error(); if (set) x = 1; console.log(x); } f(false);",
        "let x = 1; function set() { x = new Error(); } set(); console.log(x);",
        "const a = {x: 1, set() { this.x = new Error(); }}; a.set(); console.log(a.x);",
    ] {
        assert!(tracks_stack_sites(source), "{source}");
    }
}

#[test]
fn unsupported_diagnostics_respect_proven_dead_code() {
    for source in [
        "if (false) { const f = () => WebAssembly.validate(); f(); } console.log('ok');",
        "while (false) WebAssembly.validate(); console.log('ok');",
        "for (console.log('init'); 0; WebAssembly.validate()) WebAssembly.validate();",
        "function f() { return 1; WebAssembly.validate(); } console.log(f());",
        "function f() { return 1; const g = () => WebAssembly.validate(); } console.log(f());",
        "if (typeof WebAssembly === 'undefined') WebAssembly.validate(); console.log('ok');",
        "const x = true ? 1 : (() => WebAssembly.validate())(); console.log(x);",
        "false && (() => WebAssembly.validate())();",
    ] {
        let output = compile(source).unwrap_or_else(|error| panic!("{source}: {error:?}"));
        assert!(!output.contains("WebAssembly.validate"), "{output}");
    }

    let hoist = compile(
        "function f() { return g(); function g() { return (() => 3)(); } } console.log(f());",
    )
    .unwrap();
    assert!(
        hoist.contains("func.func private @tsjs_closure."),
        "{hoist}"
    );
    for source in [
        "function f() { return g(); function g() { return WebAssembly.validate(); } } f();",
        "if (flag()) WebAssembly.validate(); function flag() { return false; }",
        "let WebAssembly; if (typeof WebAssembly === 'undefined') console.trace('live');",
        "if (false) { let x; let x; }",
    ] {
        assert!(compile(source).is_err(), "{source}");
    }
}

#[test]
fn array_destructuring_catch_emits_iterator_cleanup() {
    let ir = compile("try { throw [1]; } catch ([x]) {}").unwrap();
    assert!(ir.contains("dyn.iterator.open"), "{ir}");
    assert!(ir.contains("dyn.iterator.close"), "{ir}");
}

#[test]
fn implicit_returns_end_the_block_before_exception_exits() {
    let mlir = compile("function f(x) { x + 1; } f(2);").unwrap();
    let mlir = mlir
        .lines()
        .map(|line| line.split_once(" loc(").map_or(line, |(op, _)| op))
        .collect::<Vec<_>>()
        .join("\n");
    assert_eq!(mlir.matches("\n    return\n  ^").count(), 1, "{mlir}");
    assert!(mlir.contains(" : !dyn.value\n  ^"), "{mlir}");
    assert!(!mlir.contains("\n    return\n    cf.br"), "{mlir}");
    assert!(
        mlir.lines()
            .collect::<Vec<_>>()
            .windows(2)
            .any(|lines| { lines[0].starts_with("    return %") && lines[1].starts_with("  ^") }),
        "{mlir}"
    );
}

#[test]
fn printed_errors_inside_objects_emit_stack_sites() {
    for source in [
        "console.log(new TypeError('message'));",
        "const e = TypeError(); const outer = { inner: { e } }; console.log(outer);",
        "const obj = { make: () => new Error() }; console.log(obj.make());",
    ] {
        assert!(tracks_stack_sites(source), "{source}");
    }
}

#[test]
fn array_iterator_methods_use_replaceable_builtin_values() {
    for source in [
        "const a = [1]; a.keys();",
        "Array.prototype.values;",
        "const A = Array; new A(2).entries();",
        "const a = []; a.values = () => 1; console.log(a.values());",
    ] {
        compile(source).unwrap();
    }
}

#[test]
fn console_calls_only_guard_observable_intrinsics() {
    let closed = compile("console.log('hello');").unwrap();
    assert!(closed.contains("dyn.print("), "{closed}");
    assert!(!closed.contains("dyn.intrinsic.pristine"), "{closed}");
    assert!(!closed.contains("dyn.realm."), "{closed}");

    let observable = compile("const log = console.log; console.log(log('hello'));").unwrap();
    assert!(
        observable.contains("dyn.intrinsic.pristine 0"),
        "{observable}"
    );
    assert!(
        observable.contains("dyn.realm.get \"console\", 0"),
        "{observable}"
    );
    assert!(observable.contains("dyn.invoke "), "{observable}");
}

#[test]
fn dynamic_global_lookups_keep_compiled_builtin_calls() {
    let source = "const root = Function('return this')();
        const key = 'JS' + 'ON';
        console.log(root[key] === JSON, JSON.stringify([1]), Math.max(1, 2));";
    let module = compile(source).unwrap();
    assert!(module.contains("dyn.realm.sloppy_receiver"), "{module}");
    assert!(module.contains("dyn.realm.get \"JSON\""), "{module}");
    let guarded_calls = module
        .lines()
        .filter(|line| line.contains("dyn.intrinsic.call "))
        .count();
    assert!(guarded_calls >= 2, "{module}");
    assert!(module.contains("dyn.intrinsic.pristine"), "{module}");
    assert!(module.contains("dyn.print("), "{module}");
}

#[test]
fn script_and_module_emit_distinct_top_level_receivers() {
    let script = compile("const captured = () => this; captured();").unwrap();
    assert!(script.contains("%receiver = dyn.realm.global"), "{script}");
    let module =
        tsllvm_frontend::compile_to_mlir(Path::new("t.mjs"), "const captured = () => this;")
            .unwrap();
    assert!(module.contains("%receiver = dyn.undefined"), "{module}");
}

#[test]
fn regexp_requests_native_compilation_for_unbounded_arguments() {
    for source in [
        "function pattern(x) { return new RegExp(x); }",
        "function flags(x) { return RegExp('a', x); }",
    ] {
        let mlir = compile(source).unwrap();
        assert!(mlir.contains("dyn.regexp.require"), "{mlir}");
        assert!(!mlir.contains("dyn.regexp.new"), "{mlir}");
    }
}

#[test]
fn json_specialization_preserves_allocations_on_mutable_escape() {
    let mlir = compile(
        r#"const x = [1]; console.log(JSON.stringify({z: x, 3: false}), JSON.parse("1.25"), JSON.parse('[1,2]')[0]);"#,
    )
    .unwrap();
    assert_eq!(mlir.matches("dyn.intrinsic.call ").count(), 1, "{mlir}");
    assert!(!mlir.contains("dyn.object.new"), "{mlir}");
    assert!(mlir.contains("dyn.number 0x3FF4000000000000"), "{mlir}");
    let mlir = compile(r#"let x = JSON.parse('{"x":1}'); x.x = 2; console.log(x.x);"#).unwrap();
    assert!(mlir.contains("dyn.intrinsic.call "), "{mlir}");
}
