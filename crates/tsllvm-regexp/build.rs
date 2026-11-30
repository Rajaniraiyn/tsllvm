fn main() {
    let source = "../../runtime/tsllvm_regexp_native.c";
    for path in [
        source,
        "../../runtime/tsllvm_regexp_native.h",
        "../../runtime/tsllvm_regexp_jit.h",
        "../../runtime/tsllvm_regexp_helpers.def",
        "../../runtime/tsllvm_regexp_x86_64.inc",
        "../../runtime/tsllvm_regexp_aarch64.inc",
    ] {
        println!("cargo:rerun-if-changed={path}");
    }
    if std::env::var_os("CARGO_FEATURE_NATIVE").is_some()
        && std::env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("linux")
        && matches!(
            std::env::var("CARGO_CFG_TARGET_ARCH").as_deref(),
            Ok("x86_64" | "aarch64")
        )
    {
        cc::Build::new()
            .flag_if_supported("-ffunction-sections")
            .flag_if_supported("-fdata-sections")
            .file(source)
            .compile("tsllvm_regexp_emitter");
    }
}
