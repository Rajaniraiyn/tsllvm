use std::{env, fs, path::PathBuf};

#[path = "build/intrinsic_registry.rs"]
mod intrinsic_registry;

#[cfg(feature = "backend")]
#[path = "../tsllvm-backend/llvm_config.rs"]
mod llvm_config;

fn registry_preprocessor() -> PathBuf {
    #[cfg(feature = "backend")]
    {
        use llvm_config::{clang, llvm_config, query};
        for var in ["LLVM_CONFIG", "TSLLVM_CLANG"] {
            println!("cargo:rerun-if-env-changed={var}");
        }
        println!("cargo:rerun-if-changed=../tsllvm-backend/llvm_config.rs");
        clang(|| PathBuf::from(query(&llvm_config(), &["--bindir"])))
    }
    #[cfg(not(feature = "backend"))]
    {
        println!("cargo:rerun-if-env-changed=HOST_CC");
        env::var_os("HOST_CC").map_or_else(|| PathBuf::from("cc"), PathBuf::from)
    }
}

fn main() {
    let runtime = PathBuf::from("../../runtime");
    for input in [
        "tsllvm_intrinsics.def",
        "tsllvm_typed_array_intrinsics.def",
        "tsllvm_string_html.def",
        "tsllvm_intrinsic_ids.h",
        "tsllvm_array_intrinsic_ids.h",
        "tsllvm_builtin_module_ids.h",
    ] {
        println!("cargo:rerun-if-changed={}", runtime.join(input).display());
    }
    println!("cargo:rerun-if-changed=build/intrinsic_registry.c");
    let out = PathBuf::from(env::var_os("OUT_DIR").expect("Cargo output directory"));
    let registry = intrinsic_registry::preprocess(&registry_preprocessor(), &runtime, &out);
    println!("cargo:rerun-if-env-changed=TSLLVM_EMBED_REGEXP");
    let bundled = out.join("release-regexp.a");
    if let Some(archive) = env::var_os("TSLLVM_EMBED_REGEXP") {
        println!(
            "cargo:rerun-if-changed={}",
            PathBuf::from(&archive).display()
        );
        fs::copy(&archive, &bundled).expect("embed the release RegExp archive");
    } else {
        fs::write(&bundled, []).expect("create empty release archive input");
    }
    let ffi_manifest = "../../runtime/tsllvm_ffi_types.def";
    println!("cargo:rerun-if-changed={ffi_manifest}");
    let ffi = fs::read_to_string(ffi_manifest).expect("read FFI type manifest");
    fs::write(
        out.join("intrinsic_registry.rs"),
        registry + &intrinsic_registry::ffi_types(&ffi),
    )
    .expect("write intrinsic registry");
}
