use crate::{backend_abi, llvm_config::Installation};
use std::path::Path;

pub fn compile(
    llvm: &Installation,
    cpp: &Path,
    inc: &Path,
    runtime: &Path,
    gen_inc: &Path,
    out: &Path,
) {
    std::fs::write(
        out.join("backend_abi.rs"),
        backend_abi::generate(
            cc::Build::new().get_compiler().to_command(),
            &cpp.join("BackendAbi.def"),
        ),
    )
    .unwrap();
    let mut build = cc::Build::new();
    // cc enables -Wall -Wextra. MLIR, LLVM and TableGen output are system
    // headers, so only our own sources report. Like LLVM's own build, accept
    // aggregate initializers that leave trailing fields defaulted.
    build
        .cpp(true)
        .include(inc)
        .include(runtime.join("abi"))
        .include(runtime.join("icu"))
        .flag("-isystem")
        .flag(gen_inc)
        .flag("-isystem")
        .flag(&llvm.includedir)
        .flag("-Wno-missing-field-initializers")
        .files([
            cpp.join("lib/Dialect/Dyn/DynDialect.cpp"),
            cpp.join("lib/Dialect/Dyn/DynOps.cpp"),
            cpp.join("lib/Dialect/Dyn/Transforms/EntrySlots.cpp"),
            cpp.join("lib/Dialect/Dyn/Transforms/SplitSuspensions.cpp"),
            cpp.join("lib/Conversion/DynToLLVM.cpp"),
            cpp.join("lib/Conversion/DynToLLVMValues.cpp"),
            cpp.join("lib/Conversion/DynToLLVMObjects.cpp"),
            cpp.join("lib/Conversion/DynToLLVMControl.cpp"),
            cpp.join("lib/Conversion/DynToLLVMIntl.cpp"),
            cpp.join("lib/Conversion/RuntimeDeclarations.cpp"),
            cpp.join("OptMain.cpp"),
            cpp.join("Backend.cpp"),
            cpp.join("MlirPipeline.cpp"),
            cpp.join("LlvmPipeline.cpp"),
            cpp.join("Emission.cpp"),
            cpp.join("RuntimeImport.cpp"),
        ]);
    for flag in llvm.cxxflags.split_whitespace() {
        // Keep language, ABI and macro flags; cc chooses optimization and
        // debug info from the Cargo profile.
        if flag.starts_with("-I")
            || flag.starts_with("-O")
            || flag == "-g"
            || flag.starts_with("-W")
        {
            continue;
        }
        build.flag(flag);
    }
    build.compile("tsllvm_backend");
}
