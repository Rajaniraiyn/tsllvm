use std::{
    env,
    fmt::Write as _,
    path::{Path, PathBuf},
};

const HELPERS: &str = "../../runtime/tsllvm_regexp_helpers.def";

fn camel(name: &str) -> String {
    name.split('_')
        .map(|word| word[..1].to_uppercase() + &word[1..].to_lowercase())
        .collect()
}

// Mirror the emitter's op codes from the helper manifest.
fn generate_ops(out: &Path) {
    let mut cc = cc::Build::new().get_compiler().to_command();
    for record in [
        "REGEXP_STEP",
        "REGEXP_CHARACTER",
        "REGEXP_OP",
        "REGEXP_EXIT",
    ] {
        cc.arg(format!("-D{record}(...)={record}(__VA_ARGS__)"));
    }
    let output = cc.args(["-E", "-P", "-x", "c", HELPERS]).output().unwrap();
    assert!(
        output.status.success(),
        "{}",
        String::from_utf8_lossy(&output.stderr)
    );
    let [mut steps, mut names, mut ops, mut exits] = [(); 4].map(|()| String::new());
    let mut op = 0;
    for line in String::from_utf8(output.stdout).unwrap().lines() {
        let Some((record, name)) = line.trim().split_once('(') else {
            continue;
        };
        let name = name.trim_end_matches(')');
        let variant = camel(name);
        let (out, row): (&mut String, _) = match record {
            "REGEXP_STEP" => {
                writeln!(names, "            Self::{variant} => {name:?},").unwrap();
                (&mut steps, format!("    {variant} = {op},"))
            }
            "REGEXP_CHARACTER" | "REGEXP_OP" => (&mut ops, format!("    {variant} = {op},")),
            "REGEXP_EXIT" => (&mut exits, format!("    {variant},")),
            _ => panic!("unrecognized RegExp helper record: {line}"),
        };
        writeln!(out, "{row}").unwrap();
        op += 1;
    }
    std::fs::write(
        out.join("actions.rs"),
        format!(
            "/// A matcher helper call; its discriminant is the native emitter op.\n\
             #[derive(Clone, Copy)]\npub enum Action {{\n{steps}}}\n\n\
             impl Action {{\n    pub fn name(self) -> &'static str {{\n        match self {{\n{names}        }}\n    }}\n}}\n"
        ),
    )
    .unwrap();
    std::fs::write(
        out.join("native_ops.rs"),
        format!("#[repr(u32)]\nenum Op {{\n{ops}}}\n\n#[repr(u32)]\nenum Transfer {{\n{exits}}}\n"),
    )
    .unwrap();
}

fn main() {
    let source = "../../runtime/tsllvm_regexp_native.c";
    for path in [
        source,
        "../../runtime/tsllvm_regexp_native.h",
        "../../runtime/tsllvm_regexp_jit.h",
        HELPERS,
        "../../runtime/tsllvm_regexp_x86_64.inc",
        "../../runtime/tsllvm_regexp_aarch64.inc",
    ] {
        println!("cargo:rerun-if-changed={path}");
    }
    generate_ops(&PathBuf::from(env::var_os("OUT_DIR").unwrap()));
    if std::env::var_os("CARGO_FEATURE_NATIVE").is_some()
        && std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("linux")
        && matches!(
            std::env::var("CARGO_CFG_TARGET_ARCH").as_deref(),
            Ok("x86_64" | "aarch64")
        )
    {
        cc::Build::new()
            .flag_if_supported("-ffunction-sections")
            .flag_if_supported("-fdata-sections")
            .file(source)
            .compile("tsllvm_regexp_emitter");
    }
}
