//! Reads the checked-in Rust projections of the TableGen declarations.

pub fn check_generated() {
    for path in ["Declarations.td", "generated", "def.rs"] {
        println!("cargo::rerun-if-changed=../build_support/{path}");
    }
    check_fingerprint(
        include_bytes!("Declarations.td").iter().copied(),
        include_str!("generated/declarations.fnv"),
        "declarations",
    );
}

pub fn check_fingerprint(bytes: impl Iterator<Item = u8>, expected: &str, name: &str) {
    let actual = bytes.fold(0x811c9dc5_u32, |hash, byte| {
        (hash ^ u32::from(byte)).wrapping_mul(16777619)
    });
    let expected = u32::from_str_radix(expected.trim(), 16).expect("declaration fingerprint");
    assert_eq!(
        actual, expected,
        "stale {name}. Run mise run generate:declarations."
    );
}

pub struct Row<'a> {
    pub line: &'a str,
    pub record: &'a str,
    pub fields: Vec<&'a str>,
}

pub fn rows(source: &str) -> impl Iterator<Item = Row<'_>> {
    source
        .lines()
        .map(str::trim)
        .filter(|line| !line.is_empty())
        .map(|line| {
            let (record, fields) = line
                .split_once('(')
                .and_then(|(record, fields)| Some((record.trim_end(), fields.strip_suffix(')')?)))
                .unwrap_or_else(|| panic!("invalid generated declaration: {line}"));
            Row {
                line,
                record,
                fields: fields.split(',').map(str::trim).collect(),
            }
        })
}
