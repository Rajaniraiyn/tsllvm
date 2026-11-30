use std::{env, fs, path::PathBuf};

#[path = "build/intrinsic_registry.rs"]
mod intrinsic_registry;

fn main() {
    let manifest = "../../runtime/tsllvm_intrinsics.def";
    let typed_arrays = "../../runtime/tsllvm_typed_array_intrinsics.def";
    println!("cargo:rerun-if-changed={manifest}");
    println!("cargo:rerun-if-changed={typed_arrays}");
    let source = fs::read_to_string(manifest).expect("read intrinsic manifest");
    let typed_arrays = fs::read_to_string(typed_arrays).expect("read typed-array intrinsics");
    let source = source.replace(
        "#include \"tsllvm_typed_array_intrinsics.def\"",
        &typed_arrays,
    );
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
