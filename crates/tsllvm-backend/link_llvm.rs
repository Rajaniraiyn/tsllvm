//! Link the distro shared libraries in development or a static archive in releases.

use std::fmt::Write as _;
use std::io::Write as _;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

pub fn link(cfg: &str, bindir: &Path, libdir: &Path, out: &Path) {
    println!("cargo:rerun-if-env-changed=TSLLVM_STATIC_LLVM");
    if std::env::var("TSLLVM_STATIC_LLVM").as_deref() != Ok("1") {
        println!("cargo:rustc-link-search=native={}", libdir.display());
        println!("cargo:rustc-link-lib=dylib=MLIR");
        for lib in super::query(cfg, &["--link-shared", "--libs"]).split_whitespace() {
            let name = lib.strip_prefix("-l").expect("LLVM shared library name");
            println!("cargo:rustc-link-lib=dylib={name}");
        }
        return;
    }

    let mut mlir: Vec<_> = std::fs::read_dir(libdir)
        .expect("open the LLVM library directory")
        .map(|entry| entry.expect("read LLVM library entry").file_name())
        .filter_map(|name| name.into_string().ok())
        .filter(|name| name.starts_with("libMLIR") && name.ends_with(".a"))
        .collect();
    assert!(
        !mlir.is_empty(),
        "static LLVM linking requires MLIR archives"
    );
    mlir.sort_unstable();
    let llvm = super::query(cfg, &["--link-static", "--libnames"]);

    // A single symbol index lets the linker resolve dependencies between MLIR
    // and LLVM component archives regardless of the order of their members.
    let archive = out.join("libtsllvm_llvm.a");
    let mut script = format!("CREATE \"{}\"\n", archive.display());
    for name in mlir
        .iter()
        .map(String::as_str)
        .chain(llvm.split_whitespace())
    {
        writeln!(&mut script, "ADDLIB {name}").unwrap();
    }
    script.push_str("SAVE\nEND\n");
    let mut ar = Command::new(bindir.join("llvm-ar"))
        .arg("-M")
        .current_dir(libdir)
        .stdin(Stdio::piped())
        .spawn()
        .expect("start llvm-ar");
    ar.stdin
        .take()
        .unwrap()
        .write_all(script.as_bytes())
        .expect("write the LLVM archive manifest");
    assert!(
        ar.wait().expect("wait for llvm-ar").success(),
        "llvm-ar failed"
    );

    println!("cargo:rustc-link-search=native={}", out.display());
    // Keep the large archive out of the backend rlib. Each final binary and
    // shared library still links the definitions it references.
    println!("cargo:rustc-link-lib=static:-bundle=tsllvm_llvm");
    for flag in super::query(cfg, &["--link-static", "--system-libs"]).split_whitespace() {
        if let Some(name) = flag.strip_prefix("-l") {
            if name == "zstd" && std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("macos") {
                println!("cargo:rustc-link-lib=static=zstd");
            } else {
                println!("cargo:rustc-link-lib={name}");
            }
        } else if flag == "-pthread" {
            println!("cargo:rustc-link-lib=pthread");
        } else if let Some(dir) = flag.strip_prefix("-L") {
            println!("cargo:rustc-link-search=native={dir}");
        } else {
            let path = PathBuf::from(flag);
            let name = path
                .file_name()
                .and_then(|name| name.to_str())
                .unwrap_or_default();
            let lib = name.strip_prefix("lib").and_then(|name| {
                [".so", ".dylib", ".tbd", ".a"]
                    .iter()
                    .find_map(|suffix| name.split_once(suffix))
            });
            let (lib, _) =
                lib.unwrap_or_else(|| panic!("unsupported LLVM system link flag: {flag}"));
            let dir = path.parent().expect("LLVM system library directory");
            println!("cargo:rustc-link-search=native={}", dir.display());
            if name.ends_with(".a") {
                println!("cargo:rustc-link-lib=static:-bundle={lib}");
            } else {
                println!("cargo:rustc-link-lib=dylib={lib}");
            }
        }
    }
}
