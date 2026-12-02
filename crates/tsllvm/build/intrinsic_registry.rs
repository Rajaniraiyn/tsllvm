use std::{
    fmt::Write as _,
    fs,
    path::Path,
    process::{Command, Output},
};

fn checked_output(command: &mut Command) -> Output {
    let output = command
        .output()
        .unwrap_or_else(|error| panic!("{command:?}: {error}"));
    assert!(
        output.status.success(),
        "{command:?}:\n{}",
        String::from_utf8_lossy(&output.stderr)
    );
    output
}

pub(super) fn preprocess(cc: impl Fn() -> Command, runtime: &Path, out: &Path) -> String {
    let records = checked_output(
        cc().args(["-E", "-P", "-Werror", "-I"])
            .arg(runtime)
            .arg("build/intrinsic_registry.c"),
    );
    let records = String::from_utf8(records.stdout).expect("UTF-8 intrinsic registry");
    let (rust, assertions) = generate(&records);
    let check = out.join("intrinsic_id_check.c");
    fs::write(&check, assertions).expect("write intrinsic ABI assertions");
    checked_output(
        cc().args(["-std=c11", "-fsyntax-only", "-Werror", "-I"])
            .arg(runtime)
            .arg(check),
    );
    rust
}

fn generate(source: &str) -> (String, String) {
    let mut console = String::new();
    let mut typed_arrays = String::new();
    let mut units = Vec::new();
    let mut ffi_names = String::new();
    let mut ffi_constants = String::new();
    let mut formatters = String::new();
    let mut keywords = String::new();
    let mut formatter_kinds = Vec::new();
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

    let mut assertions = concat!(
        "#include \"tsllvm_intrinsic_ids.h\"\n",
        "#include \"tsllvm_array_intrinsic_ids.h\"\n",
        "#include \"tsllvm_builtin_module_ids.h\"\n",
        "#define CHECK_ID(name, id) _Static_assert(name == id, #name \" ID drift\")\n"
    )
    .to_owned();
    for line in source
        .lines()
        .map(str::trim)
        .filter(|line| !line.is_empty())
    {
        let (record, fields) = line
            .split_once('(')
            .and_then(|(record, fields)| Some((record, fields.strip_suffix(')')?)))
            .unwrap_or_else(|| panic!("invalid preprocessed intrinsic record: {line}"));
        let fields: Vec<_> = fields.split(',').map(str::trim).collect();
        let enum_name = match (record, fields.as_slice()) {
            ("RECORD_CONSOLE_METHOD", [name, kind, keyword]) => {
                writeln!(formatters, "    {kind},").unwrap();
                writeln!(keywords, "            Self::{kind} => {keyword:?},").unwrap();
                formatter_kinds.push((*name, *kind));
                continue;
            }
            ("RECORD_CONSOLE", [name, formatter, args]) => {
                let (_, formatter) = formatter_kinds
                    .iter()
                    .find(|(c, _)| c == formatter)
                    .unwrap_or_else(|| panic!("unknown formatter in {line}"));
                writeln!(console, "    ({name:?}, Intrinsic {{ id: {id}, formatter: ConsoleFormatter::{formatter}, inspected: ConsoleArgs::{args} }}),").unwrap();
                format!("INTR_{name}")
            }
            ("RECORD_CONSTRUCTOR", [name, effects]) => {
                let input = match *effects {
                    "CompiledMatcher" => "CompiledMatcher",
                    "CompiledSource" => "CompiledSource",
                    _ => "Runtime",
                };
                writeln!(constructors, "    {name:?} => Some(Constructor {{ id: {id}, input: ConstructorInput::{input} }}),").unwrap();
                format!("INTR_{name}")
            }
            ("RECORD_MATH_METHOD", [name, length, policy]) => {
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
                format!("INTR_Math_{name}")
            }
            ("RECORD_GLOBAL_METHOD", [owner, name]) => {
                writeln!(
                    members,
                    "    ({owner:?}, {name:?}) => Some(Member::Namespace({id})),"
                )
                .unwrap();
                format!("INTR_{owner}_{name}")
            }
            ("RECORD_INTERNAL", [name]) => {
                writeln!(internal, "    {name:?} => {id},").unwrap();
                format!("INTR_{name}")
            }
            ("RECORD_TYPED_ARRAY", [name, kind]) => {
                // Kinds follow the runtime's BIN_* enumeration starting at one.
                let index = typed_arrays.lines().count() + 1;
                let bigint = kind.starts_with("BIN_BIG");
                writeln!(
                    typed_arrays,
                    "        {name:?} => Some(({index}, {bigint})),"
                )
                .unwrap();
                continue;
            }
            ("RECORD_INTL_UNIT", [unit]) => {
                units.push(*unit);
                continue;
            }
            ("RECORD_FFI", [name, constant, code]) => {
                writeln!(ffi_names, "        {name} => Some({code}),").unwrap();
                writeln!(ffi_constants, "        {constant:?} => Some({code}),").unwrap();
                continue;
            }
            ("RECORD_FFI_ALIAS", [name, code]) => {
                writeln!(ffi_names, "        {name} => Some({code}),").unwrap();
                continue;
            }
            ("RECORD_ERROR", [name]) => {
                globals.push(name);
                error_globals.push(format!("{name:?}"));
                continue;
            }
            ("RECORD_GLOBAL", [name]) => {
                globals.push(name);
                continue;
            }
            ("RECORD_ASYNC", [name]) => {
                async_globals.push(format!("{name:?}"));
                continue;
            }
            ("RECORD_ARRAY", ["Prototype" | "Static", name]) => {
                writeln!(array, "    b{name:?} => Some({array_id}),").unwrap();
                writeln!(assertions, "CHECK_ID(ARRAY_INTR_{name}, {array_id});").unwrap();
                array_id += 1;
                continue;
            }
            ("RECORD_MODULE", [name, mode, specifier])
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
                let specifier = specifier.trim_matches('"');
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
                writeln!(assertions, "CHECK_ID(BUILTIN_MODULE_{name}, {builtin_id});").unwrap();
                builtin_id += 1;
                continue;
            }
            ("RECORD_EXPORTS", [name, exports @ ..]) => {
                let name = name.to_ascii_uppercase();
                let exports = exports.join(", ");
                writeln!(
                    builtin_exports,
                    "const BUILTIN_{name}_EXPORTS: &[&str] = &[{exports}];"
                )
                .unwrap();
                continue;
            }
            _ => panic!("unrecognized preprocessed intrinsic record: {line}"),
        };
        writeln!(assertions, "CHECK_ID({enum_name}, {id});").unwrap();
        id += 1;
    }
    writeln!(
        assertions,
        "CHECK_ID(INTRINSIC_COUNT, {id});\nCHECK_ID(ARRAY_INTR_COUNT, {array_id});\nCHECK_ID(BUILTIN_MODULE_COUNT, {builtin_id});"
    )
    .unwrap();

    let globals = globals
        .iter()
        .map(|name| format!("{name:?}"))
        .collect::<Vec<_>>()
        .join(" | ");
    let async_globals = async_globals.join(" | ");
    let error_globals = error_globals.join(" | ");
    let units = units.join(" | ");
    let rust = format!(
        r#"
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
enum ConsoleFormatter {{
{formatters}}}

impl ConsoleFormatter {{
    fn keyword(self) -> &'static str {{
        match self {{
{keywords}        }}
    }}
}}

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

pub(crate) fn typed_array_kind(name: &str) -> Option<(u32, bool)> {{
    match name {{
{typed_arrays}        _ => None,
    }}
}}

pub(crate) fn intl_unit(name: &str) -> bool {{
    matches!(name, {units})
}}

pub(crate) fn ffi_type(name: &str) -> Option<char> {{
    match name {{
{ffi_names}        _ => None,
    }}
}}

pub(crate) fn ffi_type_constant(name: &str) -> Option<char> {{
    match name {{
{ffi_constants}        _ => None,
    }}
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
    );
    (rust, assertions)
}
