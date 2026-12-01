use std::fmt::Write;

pub(super) fn ffi_types(source: &str) -> String {
    let mut names = String::new();
    let mut constants = String::new();
    for line in source.lines().filter(|line| line.starts_with("FFI_")) {
        let (record, fields) = line.split_once('(').expect("FFI type record");
        let fields: Vec<_> = fields.trim_end_matches(')').split(", ").collect();
        match (record, fields.as_slice()) {
            ("FFI_TYPE", [name, export, code])
            | ("FFI_SCALAR", [name, export, code, _, _, _, _, _, _, _, _]) => {
                writeln!(names, "        {name} => Some({code}),").unwrap();
                writeln!(constants, "        {export:?} => Some({code}),").unwrap();
            }
            ("FFI_ALIAS", [name, code]) => {
                writeln!(names, "        {name} => Some({code}),").unwrap();
            }
            _ => panic!("unrecognized FFI type manifest record: {line}"),
        }
    }
    format!(
        "\npub(crate) fn ffi_type(name: &str) -> Option<char> {{\n    match name {{\n{names}        _ => None,\n    }}\n}}\n\n\
         pub(crate) fn ffi_type_constant(name: &str) -> Option<char> {{\n    match name {{\n{constants}        _ => None,\n    }}\n}}\n"
    )
}

pub(super) fn generate(source: &str) -> String {
    let mut console = String::new();
    let mut constructors = String::new();
    let mut members = String::new();
    let mut globals = vec!["Math", "console"];
    let mut error_globals = Vec::new();
    let mut internal = String::new();
    let mut array = String::new();
    let mut modules = String::new();
    let mut builtin_exports = String::new();
    let mut builtin_id = 0;
    let mut async_globals = Vec::new();
    let mut id = 0;
    let mut array_id = 0;

    // Keep ID allocation in the order of runtime/tsllvm_intrinsic_ids.h and
    // tsllvm_array_methods.h. The generated C enums use the same rows.
    for line in source.lines() {
        let Some((record, fields)) = line
            .split_once('(')
            .and_then(|(record, fields)| Some((record, fields.strip_suffix(')')?)))
        else {
            continue;
        };
        let fields: Vec<_> = fields.split(", ").collect();
        match (record, fields.as_slice()) {
            ("CONSOLE", [name, formatter, args, _, _]) => {
                let formatter = match *formatter {
                    "LOG" => "Log",
                    "ERROR" => "Error",
                    "ASSERT" => "Assert",
                    "GROUP" => "Group",
                    "GROUP_END" => "GroupEnd",
                    "COUNT" => "Count",
                    "COUNT_RESET" => "CountReset",
                    _ => panic!("unknown formatter in {line}"),
                };
                writeln!(console, "    ({name:?}, Intrinsic {{ id: {id}, formatter: ConsoleFormatter::{formatter}, inspected: ConsoleArgs::{args} }}),").unwrap();
            }
            ("CONSTRUCTOR", [name, _, _, _, _]) | ("TYPED_ARRAY_INTRINSIC", [name, _, _]) => {
                let input = match fields.get(4).copied() {
                    Some("CompiledMatcher") => "CompiledMatcher",
                    Some("CompiledSource") => "CompiledSource",
                    _ => "Runtime",
                };
                writeln!(constructors, "    {name:?} => Some(Constructor {{ id: {id}, input: ConstructorInput::{input} }}),").unwrap();
            }
            ("MATH_METHOD", [name, length, policy, _, _]) => {
                let limit = match *policy {
                    "Variadic" => "None".into(),
                    "Unary" | "Binary" | "Random" => format!("Some({length})"),
                    _ => panic!("unknown Math argument policy in {line}"),
                };
                writeln!(
                    members,
                    "    (\"Math\", {name:?}) => Some(Member::Math {{ id: {id}, limit: {limit} }}),"
                )
                .unwrap();
            }
            ("GLOBAL_METHOD", [owner, name, _, _, _]) => {
                writeln!(
                    members,
                    "    ({owner:?}, {name:?}) => Some(Member::Namespace({id})),"
                )
                .unwrap();
            }
            ("INTERNAL", [name, _]) => {
                writeln!(internal, "    {name:?} => {id},").unwrap();
            }
            ("ERROR_CONSTRUCTOR", [name, _]) => {
                globals.push(name);
                error_globals.push(format!("{name:?}"));
                continue;
            }
            (
                "NAMESPACE"
                | "NUMBER_GLOBAL"
                | "REALM_VALUE"
                | "OPTIONAL_REALM_VALUE"
                | "REALM_ACCESSOR",
                [name, ..],
            ) => {
                globals.push(name);
                continue;
            }
            (
                "ACCESSOR" | "SYMBOL_ACCESSOR" | "LAZY_METHOD" | "ITERATOR_CONSTRUCTOR",
                [_, _, _, _, _],
            ) => continue,
            ("NATIVE_ITERATOR_PROTOTYPE" | "ARRAY_PROTOTYPE_ALIAS", [_, _, _])
            | ("ARRAY_STATIC_GETTER" | "ERROR_STATIC_METHOD", [_, _]) => continue,
            ("ARRAY_METHOD", ["Prototype" | "Static", name, _, _, _]) => {
                writeln!(array, "    b{name:?} => Some({array_id}),").unwrap();
                array_id += 1;
                continue;
            }
            ("BUILTIN_MODULE", [name, _, mode]) | ("BUILTIN_MODULE_PATH", [name, _, mode, _])
                if matches!(
                    *mode,
                    "Default"
                        | "NamedOnly"
                        | "Dispatcher"
                        | "LazyDispatcher"
                        | "PrefixedNamedOnly"
                        | "PropertyAlias"
                ) =>
            {
                let specifier = fields.get(3).map_or(*name, |path| path.trim_matches('"'));
                let canonical = format!("node:{specifier}");
                let has_default = matches!(
                    *mode,
                    "Default" | "Dispatcher" | "LazyDispatcher" | "PropertyAlias"
                );
                let property_alias = *mode == "PropertyAlias";
                let dispatcher = *mode == "Dispatcher";
                let exports = name.to_ascii_uppercase();
                let pattern = if *mode == "PrefixedNamedOnly" {
                    format!("{canonical:?}")
                } else {
                    format!("{specifier:?} | {canonical:?}")
                };
                writeln!(modules, "    {pattern} => Some(&Builtin {{ name: {canonical:?}, id: {builtin_id}, has_default: {has_default}, property_alias: {property_alias}, dispatcher: {dispatcher}, exports: BUILTIN_{exports}_EXPORTS }}),").unwrap();
                builtin_id += 1;
                continue;
            }
            ("BUILTIN_EXPORTS", [name, exports @ ..]) => {
                let name = name.to_ascii_uppercase();
                let exports = exports.join(", ");
                writeln!(
                    builtin_exports,
                    "const BUILTIN_{name}_EXPORTS: &[&str] = &[{exports}];"
                )
                .unwrap();
                continue;
            }
            ("BUILTIN_METHOD" | "NODE_BUFFER_METHOD", [_, _, _, _])
            | ("NODE_BUFFER_ALIAS" | "NODE_EVENT_METHOD", [_, _, _])
            | ("NODE_EVENT_ALIAS" | "NODE_URL_PARAM_METHOD", [_, _])
            | ("NODE_BUFFER_NUMBER", [_, _, _, _, _, _, _]) => continue,
            ("ASYNC_CONSTRUCTOR", [name, _, _, _, _, _])
            | ("ASYNC_FUNCTION" | "TIMER_FUNCTION", [name, _, _])
            | ("ASYNC_VALUE", [name, _]) => {
                async_globals.push(format!("{name:?}"));
                continue;
            }
            (
                "PROMISE_METHOD" | "HOST_METHOD" | "HOST_SYMBOL_METHOD" | "HOST_ACCESSOR"
                | "HOST_EXPORT",
                [_, _, _, _],
            )
            | ("PROMISE_SYMBOL_GETTER" | "HOST_ALIAS" | "ASYNC_DISPOSABLE_METHOD", [_, _, _]) => {
                continue;
            }
            (
                "METHOD" | "ALIAS" | "GETTER" | "SYMBOL_GETTER" | "SYMBOL_METHOD" | "WELL_KNOWN"
                | "MATH_CONSTANT" | "NUMBER_CONSTANT" | "SYMBOL_ALIAS" | "INTRINSIC_TAG"
                | "REALM_CONSTANT",
                _,
            ) => continue,
            (record, _) if record.starts_with('#') || record.starts_with("//") => continue,
            _ => panic!("unrecognized intrinsic manifest record: {line}"),
        }
        id += 1;
    }

    let globals = globals
        .iter()
        .map(|name| format!("{name:?}"))
        .collect::<Vec<_>>()
        .join(" | ");
    let async_globals = async_globals.join(" | ");
    let error_globals = error_globals.join(" | ");
    format!(
        r#"
const CONSOLE_EXPORTS: &[(&str, Intrinsic)] = &[
{console}];

pub(crate) fn global_constructor(name: &str) -> Option<Constructor> {{
    match name {{
{constructors}        _ => None,
    }}
}}

pub(crate) fn global_member(owner: &str, name: &str) -> Option<Member> {{
    match (owner, name) {{
        ("console", name) => CONSOLE_EXPORTS
            .iter()
            .find_map(|&(key, intrinsic)| (name == key).then_some(Member::Console(intrinsic))),
{members}        _ => None,
    }}
}}

pub(crate) fn realm_namespace(name: &str) -> bool {{
    matches!(name, {globals})
}}

pub(crate) fn error_global(name: &str) -> bool {{
    matches!(name, {error_globals})
}}

pub(crate) fn async_global(name: &str) -> bool {{
    matches!(name, {async_globals})
}}

pub(crate) fn internal_intrinsic(name: &str) -> usize {{
    match name {{
{internal}        _ => panic!("unknown internal intrinsic {{name}}"),
    }}
}}

pub(crate) fn array_intrinsic(name: &[u8]) -> Option<usize> {{
    match name {{
{array}        _ => None,
    }}
}}

{builtin_exports}
pub(crate) fn builtin_module(name: &str) -> Option<&'static Builtin> {{
    match name {{
{modules}        _ => None,
    }}
}}
"#
    )
}
