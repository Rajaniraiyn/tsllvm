//! Generates src/lib.rs's mirror of cpp/BackendAbi.def.

use crate::def;
use std::{fmt::Write as _, path::Path, process::Command};

const RECORDS: [&str; 5] = [
    "COMPILE_OPTION",
    "COMPILE_FLAG",
    "LINK_REQUIREMENT",
    "ICU_ENTRY",
    "PHASE_TIMING",
];

pub fn generate(mut cc: Command, input: &Path) -> String {
    let source = def::preprocess(&mut cc, input, &RECORDS);
    let [
        mut options,
        mut flags,
        mut requirements,
        mut decode,
        mut timings,
    ] = [(); 5].map(|()| String::new());
    for def::Row {
        line,
        record,
        fields,
    } in def::rows(&source)
    {
        let (out, row): (&mut String, _) = match (record, fields.as_slice()) {
            ("COMPILE_OPTION", [ty, name]) => {
                let ty = match *ty {
                    "u32" => "u32",
                    "usize" => "usize",
                    "str" => "*const c_char",
                    "strs" => "*const *const c_char",
                    _ => panic!("unknown option type in {line}"),
                };
                (&mut options, format!("    {name}: {ty},"))
            }
            ("COMPILE_FLAG", [name, bit]) => (
                &mut flags,
                format!("    pub const {name}: u32 = 1 << {bit};"),
            ),
            ("LINK_REQUIREMENT", [name, bit]) => {
                writeln!(decode, "            {name}: bits & (1 << {bit}) != 0,").unwrap();
                (&mut requirements, format!("    pub {name}: bool,"))
            }
            ("PHASE_TIMING", [name]) => (&mut timings, format!("    pub {name}: u64,")),
            ("ICU_ENTRY", [_, _]) => continue,
            _ => panic!("unrecognized BackendAbi.def record: {line}"),
        };
        writeln!(out, "{row}").unwrap();
    }
    format!(
        "#[repr(C)]\n#[allow(non_snake_case)]\nstruct CompileOptionsV1 {{\n{options}}}\n\n\
         #[allow(non_upper_case_globals)]\nmod flag {{\n{flags}}}\n\n\
         /// Native link inputs the compiled program reaches.\n\
         #[derive(Default)]\npub struct NativeRequirements {{\n{requirements}}}\n\n\
         impl NativeRequirements {{\n    fn from_bits(bits: u32) -> Self {{\n        Self {{\n{decode}        }}\n    }}\n}}\n\n\
         /// Elapsed nanoseconds for the backend phases reached by one compilation.\n\
         #[derive(Default)]\n#[repr(C)]\npub struct PhaseTimings {{\n{timings}}}\n"
    )
}
