use std::{env, fs, path::PathBuf};

#[path = "../build_support/def.rs"]
mod def;
#[path = "build/intrinsic_registry.rs"]
mod intrinsic_registry;

fn check_dyn_builders() {
    let dyn_dir = "../tsllvm-backend/cpp/include/tsllvm/Dialect/Dyn";
    println!("cargo::rerun-if-changed={dyn_dir}");
    let mut inputs: Vec<_> = fs::read_dir(dyn_dir)
        .expect("read the Dyn ODS directory")
        .map(|file| file.expect("Dyn ODS input").path())
        .filter(|path| path.extension().is_some_and(|ext| ext == "td"))
        .collect();
    inputs.sort();
    def::check_fingerprint(
        inputs.into_iter().flat_map(|path| {
            fs::read(&path).unwrap_or_else(|err| panic!("{}: {err}", path.display()))
        }),
        include_str!("../build_support/generated/dyn_ops.fnv"),
        "Dyn builders",
    );
}

fn main() {
    def::check_generated();
    check_dyn_builders();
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
    let out = PathBuf::from(env::var_os("OUT_DIR").expect("Cargo output directory"));
    let registry = intrinsic_registry::generate_checked(
        || cc::Build::new().get_compiler().to_command(),
        &runtime,
        &out,
    );
    fs::write(out.join("intrinsic_registry.rs"), registry).expect("write intrinsic registry");
}
