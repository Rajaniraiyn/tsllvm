use std::{env, fs, path::PathBuf};

#[path = "build/intrinsic_registry.rs"]
mod intrinsic_registry;

fn main() {
    let manifest = "../../runtime/tsllvm_intrinsics.def";
    println!("cargo:rerun-if-changed={manifest}");
    let source = fs::read_to_string(manifest).expect("read intrinsic manifest");
    let out = PathBuf::from(env::var_os("OUT_DIR").expect("Cargo output directory"));
    fs::write(
        out.join("intrinsic_registry.rs"),
        intrinsic_registry::generate(&source),
    )
    .expect("write intrinsic registry");
}
