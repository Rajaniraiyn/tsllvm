use std::{env, fs, path::PathBuf};

#[path = "build/intrinsic_registry.rs"]
mod intrinsic_registry;

fn main() {
    let manifest = "../../runtime/tsllvm_intrinsics.def";
    println!("cargo:rerun-if-changed={manifest}");
    let source = fs::read_to_string(manifest).expect("read intrinsic manifest");
    let out = PathBuf::from(env::var_os("OUT_DIR").expect("Cargo output directory"));
    let ffi_manifest = "../../runtime/tsllvm_ffi_types.def";
    println!("cargo:rerun-if-changed={ffi_manifest}");
    let ffi = fs::read_to_string(ffi_manifest).expect("read FFI type manifest");
    fs::write(
        out.join("intrinsic_registry.rs"),
        intrinsic_registry::generate(&source) + &intrinsic_registry::ffi_types(&ffi),
    )
    .expect("write intrinsic registry");
}
