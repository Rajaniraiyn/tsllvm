//! Builds the C++ half of tsllvm against an installed LLVM/MLIR 23:
//! TableGen the dialect and passes, compile the C++ with the `cc` crate,
//! link MLIR and LLVM, and compile the runtime to bitcode that
//! the backend links into every program.
//!
//! Inputs: `LLVM_CONFIG` (default: `llvm-config`, then `llvm-config-23`).
//! The `static-llvm` feature links LLVM and MLIR archives into the binary.

use std::env;
use std::path::{Path, PathBuf};
use std::process::Command;

#[path = "build/backend_abi.rs"]
mod backend_abi;
#[path = "build/cpp.rs"]
mod cpp;
#[path = "../build_support/def.rs"]
mod def;
#[path = "build/link_llvm.rs"]
mod link_llvm;
#[path = "build/llvm_config.rs"]
mod llvm_config;
#[path = "build/runtime.rs"]
mod runtime;
#[path = "build/runtime_abi.rs"]
mod runtime_abi;
#[path = "src/runtime_clang.rs"]
mod runtime_clang;
#[path = "build/tablegen.rs"]
mod tablegen;

fn run(cmd: &mut Command) {
    let status = cmd.status().unwrap_or_else(|e| panic!("{cmd:?}: {e}"));
    assert!(status.success(), "{cmd:?} failed");
}

fn main() {
    let llvm = llvm_config::discover();
    let manifest = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let cpp = manifest.join("cpp");
    let sources = runtime::Sources::new(&manifest);
    let inc = cpp.join("include");
    let out = PathBuf::from(env::var_os("OUT_DIR").expect("Cargo output directory"))
        .canonicalize()
        .expect("resolve Cargo output directory");
    let gen_inc = out.join("include");

    tablegen::generate(
        &llvm,
        &inc,
        &gen_inc,
        &manifest.join("../build_support/RuntimeAbi.td"),
    );
    cpp::compile(&llvm, &cpp, &inc, &sources.root, &gen_inc, &out);
    let compiler = runtime::Compiler::new(&llvm.bindir);
    compiler.compile_console(&sources);
    link_llvm::link(
        &llvm.cfg,
        &llvm.version,
        &llvm.bindir,
        Path::new(&llvm.libdir),
        &out,
    );
    compiler.compile(&llvm, &manifest, &sources, &out, &gen_inc);

    println!("cargo::rerun-if-changed=build");
    println!("cargo::rerun-if-changed=../build_support/def.rs");
    println!("cargo::rerun-if-changed=../build_support/RuntimeAbi.td");
    println!("cargo::rerun-if-changed=src/runtime_clang.rs");
    println!("cargo::rerun-if-changed=cpp");
    println!("cargo::rerun-if-changed=../../runtime");
    println!("cargo::rerun-if-changed=../../third_party/ryu/ryu");
    println!("cargo::rerun-if-changed=../../third_party/fast_float/include");
    println!("cargo::rerun-if-changed=../../third_party/simdutf/include");
    println!("cargo::rerun-if-changed=../../third_party/simdutf/src");
    println!("cargo::rerun-if-changed=../../third_party/simdutf/singleheader/amalgamate.py");
    println!(
        "cargo::rerun-if-changed={}",
        sources.simdutf_patch.display()
    );
    for v in ["LLVM_CONFIG", "SDKROOT"] {
        println!("cargo::rerun-if-env-changed={v}");
    }
}
