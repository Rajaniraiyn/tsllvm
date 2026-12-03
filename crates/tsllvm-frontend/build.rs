use std::{env, fs, path::PathBuf};

#[path = "../build_support/def.rs"]
mod def;
#[path = "build/intrinsic_registry.rs"]
mod intrinsic_registry;

fn main() {
    let runtime = PathBuf::from("../../runtime/abi");
    for input in [
        "tsllvm_intrinsics.def",
        "tsllvm_console_methods.def",
        "tsllvm_typed_array_intrinsics.def",
        "tsllvm_string_html.def",
        "tsllvm_intl_units.def",
        "tsllvm_ffi_types.def",
        "tsllvm_intrinsic_ids.h",
        "tsllvm_array_intrinsic_ids.h",
        "tsllvm_builtin_module_ids.h",
    ] {
        println!("cargo::rerun-if-changed={}", runtime.join(input).display());
    }
    println!("cargo::rerun-if-changed=build/intrinsic_registry.c");
    println!("cargo::rerun-if-changed=../build_support/def.rs");
    let out = PathBuf::from(env::var_os("OUT_DIR").expect("Cargo output directory"));
    let registry = intrinsic_registry::preprocess(
        || cc::Build::new().get_compiler().to_command(),
        &runtime,
        &out,
    );
    fs::write(out.join("intrinsic_registry.rs"), registry).expect("write intrinsic registry");
}
