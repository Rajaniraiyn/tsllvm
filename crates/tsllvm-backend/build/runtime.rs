use crate::{
    llvm_config::{Installation, LLVM_MAJOR, clang, query},
    run, runtime_clang,
};
use std::{
    env,
    path::{Path, PathBuf},
    process::Command,
};

pub struct Sources {
    pub root: PathBuf,
    pub simdutf_patch: PathBuf,
    ryu: PathBuf,
    fast_float: PathBuf,
}

impl Sources {
    pub fn new(manifest: &Path) -> Self {
        let root = manifest.join("../../runtime");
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
        let simdutf_patch =
            manifest.join("../../third_party/patches/simdutf/0001-static-utf-dispatch.patch");
        Self {
            root,
            simdutf_patch,
            ryu,
            fast_float,
        }
    }
}

pub struct Compiler {
    clang: PathBuf,
    sdk: Option<String>,
}

impl Compiler {
    pub fn new(bindir: &Path) -> Self {
        let clang = clang(bindir);
        runtime_clang::version(&mut Command::new(&clang), LLVM_MAJOR)
            .unwrap_or_else(|error| panic!("{error}"));
        let sdk = if env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("macos") {
            Some(env::var("SDKROOT").unwrap_or_else(|_| query("xcrun", &["--show-sdk-path"])))
        } else {
            None
        };
        Self { clang, sdk }
    }

    pub fn compile_console(&self, sources: &Sources) {
        // The console formatter shares the runtime source. Compile it with the
        // runtime's Clang so its warnings match the runtime bitcode build.
        let mut console = cc::Build::new();
        console
            .compiler(&self.clang)
            .define("TSLLVM_CONSOLE_COMPILER", None)
            .warnings_into_errors(true)
            .flag("-Wnullable-to-nonnull-conversion")
            .flag("-ffp-contract=off")
            .include(&sources.ryu)
            .files(
                runtime_clang::VALUE_ENCODING_SOURCES
                    .iter()
                    .chain(runtime_clang::COMMON_SOURCES)
                    .map(|source| sources.root.join(source)),
            );
        if let Some(sdk) = &self.sdk {
            console.flag("-isysroot").flag(sdk);
        }
        console.compile("tsllvm_console_compiler");
        println!("cargo::rustc-link-lib=m");
    }

    pub fn compile(
        &self,
        llvm: &Installation,
        manifest: &Path,
        sources: &Sources,
        out: &Path,
        gen_inc: &Path,
    ) {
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
        run(Command::new("git")
            .current_dir(manifest.join("../.."))
            .args(["apply", "--unsafe-paths", "--directory"])
            .arg(&simdutf_sources)
            .arg(&sources.simdutf_patch));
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
        let mut codec = Command::new(&self.clang);
        codec
            .args(runtime_clang::FLAGS)
            .args(runtime_clang::SIMDUTF_FLAGS)
            .arg("-I")
            .arg(&amalgamation)
            .args(["-emit-llvm", "-c"])
            .arg(sources.root.join("strings/tsllvm_simdutf.cpp"))
            .arg("-o")
            .arg(out.join("tsllvm_simdutf.bc"));
        if let Some(sdk) = &self.sdk {
            codec.arg("-isysroot").arg(sdk);
        }
        run(&mut codec);

        let mut decimal = Command::new(&self.clang);
        decimal
            .args(runtime_clang::FLAGS)
            .args(["-std=c++17", "-fno-strict-aliasing", "-fvisibility=hidden"])
            .arg("-I")
            .arg(&sources.fast_float)
            .args(["-emit-llvm", "-c"])
            .arg(sources.root.join("numbers/tsllvm_decimal.cpp"))
            .arg("-o")
            .arg(out.join("tsllvm_decimal.bc"));
        if let Some(sdk) = &self.sdk {
            decimal.arg("-isysroot").arg(sdk);
        }
        run(&mut decimal);

        let native_common_units =
            (env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("linux")).then(|| {
                runtime_clang::COMMON_SOURCES
                    .iter()
                    .enumerate()
                    .map(|(index, source)| {
                        let object = out.join(format!("tsllvm_common_{index}.o"));
                        run(Command::new(&self.clang)
                            .args(runtime_clang::FLAGS)
                            .arg("-I")
                            .arg(&sources.ryu)
                            .arg("-c")
                            .arg(sources.root.join(source))
                            .arg("-o")
                            .arg(&object));
                        object
                    })
                    .collect::<Vec<_>>()
            });

        let temporal = env::var_os("TSLLVM_TEMPORAL_BITCODE").filter(|path| !path.is_empty());
        println!("cargo::rerun-if-env-changed=TSLLVM_TEMPORAL_BITCODE");
        let embedded_temporal = out.join("tsllvm_temporal.bc");
        if let Some(path) = &temporal {
            println!("cargo::rerun-if-changed={}", Path::new(path).display());
            std::fs::copy(path, &embedded_temporal).expect("copy Temporal provider bitcode");
        } else {
            std::fs::write(&embedded_temporal, []).expect("write empty Temporal provider");
        }
        let temporal_headers = manifest.join("../../third_party/temporal/temporal_capi/bindings/c");
        println!("cargo::rerun-if-changed={}", temporal_headers.display());
        let temporal_provider_object =
            native_common_units
                .as_ref()
                .and(temporal.as_ref())
                .map(|_| {
                    let object = out.join("tsllvm_temporal.o");
                    run(Command::new(&self.clang)
                        .args(["-O2", "-fPIC", "-ffunction-sections", "-fdata-sections"])
                        .arg("-c")
                        .arg(&embedded_temporal)
                        .arg("-o")
                        .arg(&object));
                    object
                });

        for (encoding, use_jsc) in [("nanbox", 0), ("jsc", 1)] {
            let compile_runtime = |source| {
                let mut command = Command::new(&self.clang);
                command
                    .args(runtime_clang::FLAGS)
                    .arg("-DTSLLVM_CHECK_RUNTIME_ABI")
                    .arg("-isystem")
                    .arg(gen_inc)
                    .arg("-I")
                    .arg(&sources.ryu)
                    .arg("-c")
                    .arg(format!("-DTSV_USE_JSC={use_jsc}"))
                    .arg(sources.root.join(source));
                if let Some(sdk) = &self.sdk {
                    command.arg("-isysroot").arg(sdk);
                }
                command
            };
            let units = runtime_clang::bitcode_sources()
                .enumerate()
                .map(|(index, source)| {
                    let unit = out.join(format!("tsllvm_rt_{encoding}_{index}.bc"));
                    let mut compile = compile_runtime(source);
                    compile.args(["-emit-llvm", "-DTSLLVM_WITH_FAST_FLOAT"]);
                    if temporal.is_some() && source == "tsllvm_rt.c" {
                        compile
                            .arg("-DTSLLVM_WITH_TEMPORAL")
                            .arg("-I")
                            .arg(&temporal_headers);
                    }
                    run(compile.arg("-o").arg(&unit));
                    unit
                })
                .collect::<Vec<_>>();
            run(Command::new(llvm.bindir.join("llvm-link"))
                .args(units)
                .arg("-o")
                .arg(out.join(format!("tsllvm_rt_{encoding}.bc"))));
            let temporal_runtime = out.join(format!("tsllvm_rt_{encoding}_temporal.o"));
            std::fs::write(&temporal_runtime, []).expect("write empty Temporal runtime");
            if let Some(units) = &native_common_units {
                let precompile = |source, unit: PathBuf, with_temporal: bool| {
                    let mut compile = compile_runtime(source);
                    compile.args([
                        "-DTSLLVM_PRECOMPILED_RUNTIME",
                        "-DTSLLVM_SCALAR_TEXT",
                        "-fvisibility=hidden",
                        "-fdata-sections",
                    ]);
                    if with_temporal {
                        compile
                            .arg("-DTSLLVM_WITH_TEMPORAL")
                            .arg("-I")
                            .arg(&temporal_headers);
                    }
                    run(compile.arg("-o").arg(&unit));
                    unit
                };
                let encoded_units = runtime_clang::VALUE_ENCODING_SOURCES
                    .iter()
                    .enumerate()
                    .map(|(index, &source)| {
                        precompile(
                            source,
                            out.join(format!("tsllvm_rt_{encoding}_{index}.o")),
                            false,
                        )
                    })
                    .collect::<Vec<_>>();
                run(Command::new(&self.clang)
                    .args(["-r", "-nostdlib"])
                    .args(&encoded_units)
                    .args(units)
                    .arg("-o")
                    .arg(out.join(format!("tsllvm_rt_{encoding}.o"))));
                // Programs with Temporal demand link this variant instead, so
                // the provider stays out of every other precompiled link.
                if let Some(provider) = &temporal_provider_object {
                    let encoded_units = runtime_clang::VALUE_ENCODING_SOURCES
                        .iter()
                        .zip(encoded_units)
                        .map(|(&source, unit)| {
                            if source == "tsllvm_rt.c" {
                                precompile(
                                    source,
                                    out.join(format!("tsllvm_rt_{encoding}_temporal_unit.o")),
                                    true,
                                )
                            } else {
                                unit
                            }
                        })
                        .collect::<Vec<_>>();
                    run(Command::new(&self.clang)
                        .args(["-r", "-nostdlib"])
                        .args(encoded_units)
                        .args(units)
                        .arg(provider)
                        .arg("-o")
                        .arg(&temporal_runtime));
                }
            }
        }

        if env::var("CARGO_CFG_TARGET_OS").as_deref() == Ok("linux") {
            run(Command::new(&self.clang)
                .args(runtime_clang::FLAGS)
                .args(["-c", "-fvisibility=hidden", "-fdata-sections"])
                .arg(sources.root.join("strings/tsllvm_normalize.c"))
                .arg("-o")
                .arg(out.join("tsllvm_normalize.o")));
        }

        // Bundle the runtime for foreign builds from the same directory Cargo
        // tracks for the embedded host bitcode.
        bundle_runtime(
            &sources.root,
            &sources.ryu,
            temporal.as_ref().map(|_| temporal_headers.as_path()),
            &out.join("runtime_sources.rs"),
        );
        println!("cargo::rustc-env=TSLLVM_LLVM_MAJOR={LLVM_MAJOR}");

        let target = if self.sdk.is_some() {
            // Darwin's driver triple can differ from the deployment triple
            // recorded in the bitcode after applying SDK settings.
            let ir = out.join("runtime-target.ll");
            run(Command::new(llvm.bindir.join("llvm-dis"))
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
                self.clang.to_str().expect("UTF-8 Clang path"),
                &["-print-target-triple"],
            )
        };
        println!("cargo::rustc-env=TSLLVM_RUNTIME_TARGET={target}");
    }
}

fn bundle_runtime(runtime: &Path, ryu: &Path, temporal_headers: Option<&Path>, output: &Path) {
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
    if let Some(directory) = temporal_headers {
        let mut headers: Vec<_> = std::fs::read_dir(directory)
            .unwrap()
            .map(|entry| entry.unwrap().path())
            .filter(|path| path.extension().is_some_and(|ext| ext == "h"))
            .collect();
        headers.sort();
        for path in headers {
            let relative = Path::new("temporal-capi").join(path.file_name().unwrap());
            writeln!(sources, "    ({relative:?}, include_bytes!({path:?})),").unwrap();
        }
    }
    sources.push_str("]\n");
    std::fs::write(output, sources).unwrap();
}
