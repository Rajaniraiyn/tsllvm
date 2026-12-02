use std::{env, fs, path::PathBuf};

#[path = "build/intrinsic_registry.rs"]
mod intrinsic_registry;

fn main() {
    if let Ok(libdir) = env::var("DEP_TSLLVM_BACKEND_LLVM_LIBDIR") {
        println!("cargo::rustc-link-arg=-Wl,-rpath,{libdir}");
    }
    let runtime = PathBuf::from("../../runtime");
    for input in [
        "tsllvm_intrinsics.def",
        "tsllvm_console_methods.def",
        "tsllvm_typed_array_intrinsics.def",
        "tsllvm_string_html.def",
        "tsllvm_intrinsic_ids.h",
        "tsllvm_array_intrinsic_ids.h",
        "tsllvm_builtin_module_ids.h",
    ] {
        println!("cargo::rerun-if-changed={}", runtime.join(input).display());
    }
    println!("cargo::rerun-if-changed=build/intrinsic_registry.c");
    let out = PathBuf::from(env::var_os("OUT_DIR").expect("Cargo output directory"));
    let registry = intrinsic_registry::preprocess(
        || cc::Build::new().get_compiler().to_command(),
        &runtime,
        &out,
    );
    println!("cargo::rerun-if-env-changed=TSLLVM_EMBED_REGEXP");
    let bundled = out.join("release-regexp.a");
    if let Some(archive) = env::var_os("TSLLVM_EMBED_REGEXP").filter(|path| !path.is_empty()) {
        println!(
            "cargo::rerun-if-changed={}",
            PathBuf::from(&archive).display()
        );
        fs::copy(&archive, &bundled).expect("embed the release RegExp archive");
    } else {
        fs::write(&bundled, []).expect("create empty release archive input");
    }
    let ffi_manifest = "../../runtime/tsllvm_ffi_types.def";
    println!("cargo::rerun-if-changed={ffi_manifest}");
    let ffi = fs::read_to_string(ffi_manifest).expect("read FFI type manifest");
    fs::write(
        out.join("intrinsic_registry.rs"),
        registry + &intrinsic_registry::ffi_types(&ffi),
    )
    .expect("write intrinsic registry");
}
