use serde_json::Value;
use std::{fmt::Write as _, fs, path::Path, process::Command};

fn text(value: &Value) -> &str {
    value.as_str().expect("TableGen string")
}

fn list(value: &Value) -> &[Value] {
    value.as_array().expect("TableGen list")
}

fn reference(value: &Value) -> &str {
    text(&value["def"])
}

pub fn generate(tblgen: &Path, input: &Path, output_dir: &Path) {
    let output = Command::new(tblgen)
        .arg("--dump-json")
        .arg("-I")
        .arg(input.parent().expect("runtime ABI source directory"))
        .arg(input)
        .output()
        .expect("run llvm-tblgen on the runtime ABI");
    assert!(
        output.status.success(),
        "{}: {}",
        input.display(),
        String::from_utf8_lossy(&output.stderr)
    );
    let records: Value = serde_json::from_slice(&output.stdout).expect("runtime ABI records");
    let mut choices = String::new();
    for name in list(&records["!instanceof"]["DecimalParserChoice"])
        .iter()
        .map(text)
    {
        let choice = &records[name];
        writeln!(
            choices,
            "DECIMAL_POLICY({name}, {:?}, {:?})",
            text(&choice["Spelling"]),
            text(&choice["Description"])
        )
        .unwrap();
    }
    fs::write(output_dir.join("DecimalParserChoices.inc"), choices).unwrap();

    let mut entries: Vec<_> = list(&records["!instanceof"]["RuntimeEntry"])
        .iter()
        .map(text)
        .collect();
    entries.sort_unstable();

    let mut prototypes = String::new();
    let mut parameters = String::new();
    let mut signatures = String::from("static constexpr RuntimeEntry entries[] = {\n");
    for name in entries {
        let entry = &records[name];
        let result = &records[reference(&entry["Result"])];
        let args: Vec<_> = list(&entry["Parameters"])
            .iter()
            .map(|value| &records[reference(value)])
            .collect();
        let c_args = if args.is_empty() {
            "void".into()
        } else {
            args.iter()
                .map(|arg| text(&arg["CType"]))
                .collect::<Vec<_>>()
                .join(", ")
        };
        let mut attrs = Vec::new();
        write!(prototypes, "extern ").unwrap();
        for attribute in list(&entry["CAttributes"]).iter().map(text) {
            if attribute == "RT_COLD_PATH" {
                write!(prototypes, "RT_COLD_PATH ").unwrap();
            } else {
                attrs.push(attribute);
            }
        }
        write!(prototypes, "{} {name}({c_args})", text(&result["CType"])).unwrap();
        if !attrs.is_empty() {
            write!(prototypes, " __attribute__(({}))", attrs.join(", ")).unwrap();
        }
        writeln!(prototypes, ";").unwrap();

        let llvm_args = if args.is_empty() {
            "{}".into()
        } else {
            let args = args
                .iter()
                .map(|arg| format!("RuntimeType::{}", text(&arg["LLVMType"])))
                .collect::<Vec<_>>()
                .join(", ");
            writeln!(
                parameters,
                "static constexpr RuntimeType {name}_args[] = {{{args}}};"
            )
            .unwrap();
            format!("{name}_args")
        };
        let mut cold = false;
        let mut noreturn = false;
        for attr in list(&entry["LLVMAttributes"]).iter().map(text) {
            match attr {
                "cold" => cold = true,
                "noreturn" => noreturn = true,
                _ => panic!("unknown LLVM attribute {attr} for {name}"),
            }
        }
        writeln!(
            signatures,
            "  {{\"{name}\", RuntimeType::{}, {llvm_args}, {cold}, {noreturn}}},",
            text(&result["LLVMType"])
        )
        .unwrap();
    }
    signatures.push_str("};\n");
    fs::write(output_dir.join("RuntimePrototypes.h"), prototypes).unwrap();
    parameters.push_str(&signatures);
    fs::write(output_dir.join("RuntimeEntries.inc"), parameters).unwrap();

    let mut patterns = String::new();
    for op in list(&records["!instanceof"]["RuntimePattern"])
        .iter()
        .map(text)
    {
        let pattern = &records[op];
        let entry = reference(&pattern["Entry"]);
        let getter = text(&pattern["Attribute"]);
        let attribute = if getter.is_empty() {
            "nullptr".into()
        } else {
            format!("&dyn::{op}::{getter}")
        };
        writeln!(
            patterns,
            "template <> struct RuntimePatternConfig<dyn::{op}> {{\n\
             static constexpr StringLiteral entry = \"{entry}\";\n\
             static constexpr auto attribute = {attribute};\n\
             static ArrayRef<RuntimeCallProvider> providers() {{"
        )
        .unwrap();
        let providers = list(&pattern["Providers"]);
        if providers.is_empty() {
            writeln!(patterns, "return {{}};").unwrap();
        } else {
            writeln!(
                patterns,
                "static constexpr RuntimeCallProvider values[] = {{"
            )
            .unwrap();
            for provider in providers.iter().map(text) {
                writeln!(
                    patterns,
                    "runtimeCallProvider<decltype(&{provider})>(\"{provider}\"),"
                )
                .unwrap();
            }
            writeln!(patterns, "}};\nreturn values;").unwrap();
        }
        writeln!(patterns, "}}\n}};").unwrap();
    }
    fs::write(output_dir.join("RuntimePatterns.inc"), patterns).unwrap();
}
