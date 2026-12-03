//! Builds the C++ half of tsllvm against an installed LLVM/MLIR 23:
//! TableGen the dialect and passes, compile the C++ with the `cc` crate,
//! link MLIR and LLVM, and compile the runtime to bitcode that
//! the backend links into every program.
//!
//! Inputs: `LLVM_CONFIG` (default: `llvm-config`, then `llvm-config-23`).
//! The `static-llvm` feature links LLVM and MLIR archives into the binary.

use std::env;
use std::path::{Path, PathBuf};
use std::process::Command;

#[path = "build/backend_abi.rs"]
mod backend_abi;
#[path = "../build_support/def.rs"]
mod def;
#[path = "build/link_llvm.rs"]
mod link_llvm;
#[path = "build/llvm_config.rs"]
mod llvm_config;
#[path = "build/runtime_abi.rs"]
mod runtime_abi;
use llvm_config::{LLVM_MAJOR, clang, llvm_config, query};
#[path = "src/runtime_clang.rs"]
mod runtime_clang;

fn run(cmd: &mut Command) {
    let status = cmd.status().unwrap_or_else(|e| panic!("{cmd:?}: {e}"));
    assert!(status.success(), "{cmd:?} failed");
}

fn bundle_runtime(runtime: &Path, ryu: &Path, output: &Path) {
    use std::fmt::Write as _;

    let icu = runtime.join("icu");
    let mut directories = vec![runtime.to_path_buf()];
    let mut files = Vec::new();
    while let Some(directory) = directories.pop() {
        for entry in std::fs::read_dir(directory).unwrap() {
            let path = entry.unwrap().path();
            if path.is_dir() {
                directories.push(path);
            } else if path.starts_with(&icu) && path.extension().is_some_and(|ext| ext == "c") {
                // ICU adapter sources go into the provider archive. The
                // runtime only includes their headers.
            } else {
                files.push(path);
            }
        }
    }
    files.sort();
    let mut sources = String::from("&[\n");
    for path in files {
        let relative = path.strip_prefix(runtime).unwrap().to_str().unwrap();
        writeln!(sources, "    ({relative:?}, include_bytes!({path:?})),").unwrap();
    }
    for file in [
        "common.h",
        "d2s.c",
        "d2s_intrinsics.h",
        "d2s_small_table.h",
        "digit_table.h",
        "ryu.h",
    ] {
        let relative = format!("ryu/{file}");
        let path = ryu.join(&relative);
        writeln!(sources, "    ({relative:?}, include_bytes!({path:?})),").unwrap();
    }
    sources.push_str("]\n");
    std::fs::write(output, sources).unwrap();
}

fn main() {
    let cfg = llvm_config();
    let version = query(&cfg, &["--version"]);
    assert_eq!(
        version.split('.').next(),
        Some(LLVM_MAJOR),
        "tsllvm needs LLVM {LLVM_MAJOR}, found {version}"
    );
    let bindir = PathBuf::from(query(&cfg, &["--bindir"]));
    let includedir = query(&cfg, &["--includedir"]);
    let libdir = query(&cfg, &["--libdir"]);
    let cxxflags = query(&cfg, &["--cxxflags"]);

    let manifest = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let cpp = manifest.join("cpp");
    let runtime = manifest.join("../../runtime");
    let ryu = manifest.join("../../third_party/ryu");
    let fast_float = manifest.join("../../third_party/fast_float/include");
    assert!(
        ryu.join("ryu/d2s.c").is_file(),
        "missing Ryu sources: run git submodule update --init --recursive"
    );
    assert!(
        fast_float.join("fast_float/fast_float.h").is_file(),
        "missing fast_float sources: run git submodule update --init --recursive"
    );
    let inc = cpp.join("include");
    let out = PathBuf::from(env::var_os("OUT_DIR").expect("Cargo output directory"))
        .canonicalize()
        .expect("resolve Cargo output directory");
    let gen_inc = out.join("include");

    // --- TableGen -------------------------------------------------------
    let tblgen = bindir.join("mlir-tblgen");
    let tg = |td: &Path, args: &[&str], dest: &Path| {
        std::fs::create_dir_all(dest.parent().unwrap()).unwrap();
        run(Command::new(&tblgen)
            .args(args)
            .arg("-I")
            .arg(&inc)
            .arg("-I")
            .arg(&includedir)
            .arg(td)
            .arg("-o")
            .arg(dest));
    };
    let dyn_td = inc.join("tsllvm/Dialect/Dyn/DynOps.td");
    let dyn_out = gen_inc.join("tsllvm/Dialect/Dyn");
    for (args, file) in [
        (&["-gen-op-decls"][..], "DynOps.h.inc"),
        (&["-gen-op-defs"], "DynOps.cpp.inc"),
        (&["-gen-enum-decls"], "DynEnums.h.inc"),
        (&["-gen-enum-defs"], "DynEnums.cpp.inc"),
        (
            &["-gen-attrdef-decls", "-attrdefs-dialect=dyn"],
            "DynAttrs.h.inc",
        ),
        (
            &["-gen-attrdef-defs", "-attrdefs-dialect=dyn"],
            "DynAttrs.cpp.inc",
        ),
        (
            &["-gen-dialect-decls", "-dialect=dyn"],
            "DynOpsDialect.h.inc",
        ),
        (
            &["-gen-dialect-defs", "-dialect=dyn"],
            "DynOpsDialect.cpp.inc",
        ),
        (
            &["-gen-typedef-decls", "-typedefs-dialect=dyn"],
            "DynOpsTypes.h.inc",
        ),
        (
            &["-gen-typedef-defs", "-typedefs-dialect=dyn"],
            "DynOpsTypes.cpp.inc",
        ),
    ] {
        tg(&dyn_td, args, &dyn_out.join(file));
    }
    tg(
        &inc.join("tsllvm/Conversion/Passes.td"),
        &["-gen-pass-decls", "-name", "Conversion"],
        &gen_inc.join("tsllvm/Conversion/Passes.h.inc"),
    );
    tg(
        &inc.join("tsllvm/Dialect/Dyn/Transforms/Passes.td"),
        &["-gen-pass-decls", "-name", "DynTransforms"],
        &gen_inc.join("tsllvm/Dialect/Dyn/Transforms/Passes.h.inc"),
    );
    runtime_abi::generate(
        &bindir.join("llvm-tblgen"),
        &manifest.join("../build_support/RuntimeAbi.td"),
        &gen_inc,
    );

    // --- C++ --------------------------------------------------------------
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
        .include(&inc)
        .include(runtime.join("abi"))
        .include(runtime.join("icu"))
        .flag("-isystem")
        .flag(&gen_inc)
        .flag("-isystem")
        .flag(&includedir)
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
    for flag in cxxflags.split_whitespace() {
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
    let clang = clang(&bindir);
    runtime_clang::version(&mut Command::new(&clang), LLVM_MAJOR)
        .unwrap_or_else(|error| panic!("{error}"));
    let sdk = if env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("macos") {
        Some(env::var("SDKROOT").unwrap_or_else(|_| query("xcrun", &["--show-sdk-path"])))
    } else {
        None
    };

    // The console formatter shares the runtime source. Compile it with the
    // runtime's Clang so its warnings match the runtime bitcode build.
    let mut console = cc::Build::new();
    console
        .compiler(&clang)
        .define("TSLLVM_CONSOLE_COMPILER", None)
        .warnings_into_errors(true)
        .flag("-Wnullable-to-nonnull-conversion")
        .flag("-ffp-contract=off")
        .include(&ryu)
        .file(runtime.join("tsllvm_rt.c"));
    if let Some(sdk) = &sdk {
        console.flag("-isysroot").flag(sdk);
    }
    console.compile("tsllvm_console_compiler");
    println!("cargo::rustc-link-lib=m");

    link_llvm::link(&cfg, &version, &bindir, Path::new(&libdir), &out);

    // --- Runtime bitcode -------------------------------------------------
    let simdutf = manifest.join("../../third_party/simdutf");
    let simdutf_sources = out.join("simdutf-sources");
    let amalgamation = out.join("simdutf");
    let amalgamate = simdutf.join("singleheader/amalgamate.py");
    assert!(
        amalgamate.is_file(),
        "missing simdutf sources: run git submodule update --init --recursive"
    );
    if simdutf_sources.exists() {
        std::fs::remove_dir_all(&simdutf_sources).unwrap();
    }
    std::fs::create_dir(&simdutf_sources).unwrap();
    run(Command::new("cp")
        .arg("-R")
        .arg(simdutf.join("src"))
        .arg(simdutf.join("include"))
        .arg(&simdutf_sources));
    let simdutf_patch =
        manifest.join("../../third_party/patches/simdutf/0001-static-utf-dispatch.patch");
    run(Command::new("git")
        .current_dir(manifest.join("../.."))
        .args(["apply", "--unsafe-paths", "--directory"])
        .arg(&simdutf_sources)
        .arg(&simdutf_patch));
    run(Command::new("python3")
        .arg(amalgamate)
        .arg("--source-dir")
        .arg(simdutf_sources.join("src"))
        .arg("--include-dir")
        .arg(simdutf_sources.join("include"))
        .args([
            "--with-utf8",
            "--with-utf16",
            "--no-zip",
            "--no-readme",
            "--output-dir",
        ])
        .arg(&amalgamation));
    let mut codec = Command::new(&clang);
    codec
        .args(runtime_clang::FLAGS)
        .args(runtime_clang::SIMDUTF_FLAGS)
        .arg("-I")
        .arg(&amalgamation)
        .args(["-emit-llvm", "-c"])
        .arg(runtime.join("strings/tsllvm_simdutf.cpp"))
        .arg("-o")
        .arg(out.join("tsllvm_simdutf.bc"));
    if let Some(sdk) = &sdk {
        codec.arg("-isysroot").arg(sdk);
    }
    run(&mut codec);

    let mut decimal = Command::new(&clang);
    decimal
        .args(runtime_clang::FLAGS)
        .args(["-std=c++17", "-fno-strict-aliasing", "-fvisibility=hidden"])
        .arg("-I")
        .arg(&fast_float)
        .args(["-emit-llvm", "-c"])
        .arg(runtime.join("numbers/tsllvm_decimal.cpp"))
        .arg("-o")
        .arg(out.join("tsllvm_decimal.bc"));
    if let Some(sdk) = &sdk {
        decimal.arg("-isysroot").arg(sdk);
    }
    run(&mut decimal);

    for (encoding, use_jsc) in [("nanbox", 0), ("jsc", 1)] {
        let compile_runtime = || {
            let mut command = Command::new(&clang);
            command
                .args(runtime_clang::FLAGS)
                .arg("-DTSLLVM_CHECK_RUNTIME_ABI")
                .arg("-isystem")
                .arg(&gen_inc)
                .arg("-I")
                .arg(&ryu)
                .arg("-c")
                .arg(format!("-DTSV_USE_JSC={use_jsc}"))
                .arg(runtime.join("tsllvm_rt.c"));
            if let Some(sdk) = &sdk {
                command.arg("-isysroot").arg(sdk);
            }
            command
        };
        run(compile_runtime()
            .args(["-emit-llvm", "-DTSLLVM_WITH_FAST_FLOAT"])
            .arg("-o")
            .arg(out.join(format!("tsllvm_rt_{encoding}.bc"))));
        if env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("linux") {
            run(compile_runtime()
                .args([
                    "-DTSLLVM_PRECOMPILED_RUNTIME",
                    "-DTSLLVM_SCALAR_TEXT",
                    "-fvisibility=hidden",
                    "-fdata-sections",
                ])
                .arg("-o")
                .arg(out.join(format!("tsllvm_rt_{encoding}.o"))));
        }
    }

    if env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("linux") {
        run(Command::new(&clang)
            .args(runtime_clang::FLAGS)
            .args(["-c", "-fvisibility=hidden", "-fdata-sections"])
            .arg(runtime.join("strings/tsllvm_normalize.c"))
            .arg("-o")
            .arg(out.join("tsllvm_normalize.o")));
    }

    // Bundle the runtime for foreign builds from the same directory Cargo
    // tracks for the embedded host bitcode.
    bundle_runtime(&runtime, &ryu, &out.join("runtime_sources.rs"));
    println!("cargo::rustc-env=TSLLVM_LLVM_MAJOR={LLVM_MAJOR}");

    let target = if sdk.is_some() {
        // Darwin's driver triple can differ from the deployment triple
        // recorded in the bitcode after applying SDK settings.
        let ir = out.join("runtime-target.ll");
        run(Command::new(bindir.join("llvm-dis"))
            .arg(out.join("tsllvm_rt_nanbox.bc"))
            .arg("-o")
            .arg(&ir));
        let text = std::fs::read_to_string(&ir).expect("read runtime LLVM IR");
        std::fs::remove_file(&ir).expect("remove runtime target probe");
        text.lines()
            .find_map(|line| line.strip_prefix("target triple = \"")?.strip_suffix('"'))
            .expect("runtime LLVM IR has a target triple")
            .to_owned()
    } else {
        query(
            clang.to_str().expect("UTF-8 Clang path"),
            &["-print-target-triple"],
        )
    };
    println!("cargo::rustc-env=TSLLVM_RUNTIME_TARGET={target}");

    println!("cargo::rerun-if-changed=build");
    println!("cargo::rerun-if-changed=../build_support/def.rs");
    println!("cargo::rerun-if-changed=../build_support/RuntimeAbi.td");
    println!("cargo::rerun-if-changed=src/runtime_clang.rs");
    println!("cargo::rerun-if-changed=cpp");
    println!("cargo::rerun-if-changed=../../runtime");
    println!("cargo::rerun-if-changed=../../third_party/ryu/ryu");
    println!("cargo::rerun-if-changed=../../third_party/fast_float/include");
    println!("cargo::rerun-if-changed=../../third_party/simdutf/include");
    println!("cargo::rerun-if-changed=../../third_party/simdutf/src");
    println!("cargo::rerun-if-changed=../../third_party/simdutf/singleheader/amalgamate.py");
    println!("cargo::rerun-if-changed={}", simdutf_patch.display());
    for v in ["LLVM_CONFIG", "SDKROOT"] {
        println!("cargo::rerun-if-env-changed={v}");
    }
}
