//! Builds the C++ half of tsllvm against an installed LLVM/MLIR 23:
//! TableGen the dialect and passes, compile the C++ with the `cc` crate,
//! link `libMLIR.so` + `libLLVM.so`, and compile the runtime to bitcode that
//! the backend links into every program.
//!
//! Inputs: `LLVM_CONFIG` (default: `llvm-config-23`, then `llvm-config`).

use std::env;
use std::path::{Path, PathBuf};
use std::process::Command;

mod link_llvm;
mod llvm_config;
use llvm_config::{LLVM_MAJOR, clang, llvm_config, query};
mod runtime_clang;

fn run(cmd: &mut Command) {
    let status = cmd.status().unwrap_or_else(|e| panic!("{cmd:?}: {e}"));
    assert!(status.success(), "{cmd:?} failed");
}

fn bundle_runtime(runtime: &Path, ryu: &Path, fast_float: &Path, output: &Path) {
    use std::fmt::Write as _;

    let mut directories = vec![runtime.to_path_buf()];
    let mut files = Vec::new();
    while let Some(directory) = directories.pop() {
        for entry in std::fs::read_dir(directory).unwrap() {
            let entry = entry.unwrap();
            if entry.file_type().unwrap().is_dir() {
                directories.push(entry.path());
            } else {
                files.push(entry.path());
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
    let mut headers = std::fs::read_dir(fast_float.join("fast_float"))
        .unwrap()
        .map(|entry| entry.unwrap().path())
        .filter(|path| path.extension().is_some_and(|ext| ext == "h"))
        .collect::<Vec<_>>();
    headers.sort();
    for path in headers {
        let relative = path.strip_prefix(fast_float).unwrap().to_str().unwrap();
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
    let out = PathBuf::from(env::var("OUT_DIR").unwrap());
    let gen_inc = out.join("include");

    // --- TableGen -------------------------------------------------------
    let tblgen = env::var("MLIR_TBLGEN")
        .map(PathBuf::from)
        .unwrap_or(bindir.join("mlir-tblgen"));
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

    // --- C++ --------------------------------------------------------------
    let mut build = cc::Build::new();
    build
        .cpp(true)
        .warnings(false)
        .include(&inc)
        .include(&runtime)
        .include(&gen_inc)
        .include(&includedir)
        .files([
            cpp.join("lib/Dialect/Dyn/DynDialect.cpp"),
            cpp.join("lib/Dialect/Dyn/DynOps.cpp"),
            cpp.join("lib/Conversion/DynToLLVM.cpp"),
            cpp.join("OptMain.cpp"),
            cpp.join("Backend.cpp"),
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
    // --- Runtime bitcode -------------------------------------------------
    let clang = clang(|| bindir.clone());
    runtime_clang::version(&mut Command::new(&clang), LLVM_MAJOR)
        .unwrap_or_else(|error| panic!("{error}"));
    let sdk = if env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("macos") {
        Some(env::var("SDKROOT").unwrap_or_else(|_| query("xcrun", &["--show-sdk-path"])))
    } else {
        None
    };
    let clang_command = || {
        let mut command = Command::new(&clang);
        command.args(runtime_clang::FLAGS);
        if let Some(sdk) = &sdk {
            command.arg("-isysroot").arg(sdk);
        }
        command
    };
    let decimal_bitcode = out.join("tsllvm_decimal.bc");
    run(clang_command()
        .args(runtime_clang::DECIMAL_FLAGS)
        .arg("-I")
        .arg(&fast_float)
        .args(["-emit-llvm", "-c"])
        .arg(runtime.join("tsllvm_decimal.cpp"))
        .arg("-o")
        .arg(&decimal_bitcode));

    let decimal_object = out.join("tsllvm_decimal.o");
    run(clang_command()
        .arg("-c")
        .arg(&decimal_bitcode)
        .arg("-o")
        .arg(&decimal_object));
    cc::Build::new()
        .define("TSLLVM_CONSOLE_COMPILER", None)
        .flag_if_supported("-ffp-contract=off")
        .include(&ryu)
        .file(runtime.join("tsllvm_rt.c"))
        .object(&decimal_object)
        .compile("tsllvm_console_compiler");
    println!("cargo:rustc-link-lib=m");

    link_llvm::link(&cfg, &bindir, Path::new(&libdir), &out);

    let c_bitcode = out.join("tsllvm_rt_c.bc");
    let llvm_link = runtime_clang::llvm_link(&bindir.join("clang"), LLVM_MAJOR);
    let link_runtime = |output: &Path| {
        run(Command::new(&llvm_link)
            .arg(&c_bitcode)
            .arg(&decimal_bitcode)
            .arg("-o")
            .arg(output));
    };
    for (encoding, use_jsc) in [("nanbox", 0), ("jsc", 1)] {
        let compile_runtime = || {
            let mut command = clang_command();
            command
                .arg("-I")
                .arg(&ryu)
                .args(["-emit-llvm", "-c"])
                .arg(format!("-DTSV_USE_JSC={use_jsc}"))
                .arg(runtime.join("tsllvm_rt.c"))
                .arg("-o")
                .arg(&c_bitcode);
            command
        };
        run(&mut compile_runtime());
        link_runtime(&out.join(format!("tsllvm_rt_{encoding}.bc")));
        if env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("linux") {
            run(compile_runtime().args(["-DTSLLVM_PRECOMPILED_RUNTIME", "-fvisibility=hidden"]));
            let precompiled = out.join("tsllvm_rt_precompiled.bc");
            link_runtime(&precompiled);
            run(clang_command()
                .args(["-c", "-fdata-sections"])
                .arg(precompiled)
                .arg("-o")
                .arg(out.join(format!("tsllvm_rt_{encoding}.o"))));
        }
    }

    if env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("linux") {
        run(Command::new(&clang)
            .args(runtime_clang::FLAGS)
            .args(["-c", "-fvisibility=hidden", "-fdata-sections"])
            .arg(runtime.join("tsllvm_normalize.c"))
            .arg("-o")
            .arg(out.join("tsllvm_normalize.o")));
    }

    // Bundle the runtime for foreign builds from the same directory Cargo
    // tracks for the embedded host bitcode.
    bundle_runtime(&runtime, &ryu, &fast_float, &out.join("runtime_sources.rs"));
    println!("cargo:rustc-env=TSLLVM_LLVM_MAJOR={LLVM_MAJOR}");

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
    println!("cargo:rustc-env=TSLLVM_RUNTIME_TARGET={target}");

    println!("cargo:rerun-if-changed=link_llvm.rs");
    println!("cargo:rerun-if-changed=llvm_config.rs");
    println!("cargo:rerun-if-changed=runtime_clang.rs");
    println!("cargo:rerun-if-changed=cpp");
    println!("cargo:rerun-if-changed=../../runtime");
    println!("cargo:rerun-if-changed=../../third_party/ryu/ryu");
    println!("cargo:rerun-if-changed=../../third_party/fast_float/include");
    for v in ["LLVM_CONFIG", "MLIR_TBLGEN", "TSLLVM_CLANG", "SDKROOT"] {
        println!("cargo:rerun-if-env-changed={v}");
    }
}
