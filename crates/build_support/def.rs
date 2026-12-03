//! Reads preprocessed X-macro tables for the Cargo build scripts.

use std::{path::Path, process::Command};

pub fn preprocess(cc: &mut Command, input: &Path, records: &[&str]) -> String {
    // A self-referencing macro survives preprocessing as a row.
    for record in records {
        cc.arg(format!("-D{record}(...)={record}(__VA_ARGS__)"));
    }
    let output = cc
        .args(["-E", "-P", "-x", "c"])
        .arg(input)
        .output()
        .unwrap_or_else(|error| panic!("{cc:?}: {error}"));
    assert!(
        output.status.success(),
        "{cc:?}:\n{}",
        String::from_utf8_lossy(&output.stderr)
    );
    String::from_utf8(output.stdout).expect("UTF-8 preprocessed declarations")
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
                .unwrap_or_else(|| panic!("invalid preprocessed declaration: {line}"));
            Row {
                line,
                record,
                fields: fields.split(',').map(str::trim).collect(),
            }
        })
}
