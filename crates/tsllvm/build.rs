use std::{env, fs, path::PathBuf};

fn main() {
    if let Ok(libdir) = env::var("DEP_TSLLVM_BACKEND_LLVM_LIBDIR") {
        println!("cargo::rustc-link-arg=-Wl,-rpath,{libdir}");
    }
    let out = PathBuf::from(env::var_os("OUT_DIR").expect("Cargo output directory"));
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
}
