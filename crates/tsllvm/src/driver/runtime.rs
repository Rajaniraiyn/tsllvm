use std::borrow::Cow;
use std::fmt::Write as _;
use std::fs::{self, OpenOptions};
use std::io;
use std::path::{Path, PathBuf};
use std::process::Command;

use sha2::{Digest, Sha256};
use tsllvm_backend::{
    LLVM_MAJOR, RUNTIME_SOURCES, RUNTIME_TARGET, TEMPORAL_BITCODE, runtime_clang,
};

use super::{
    BuildError, BuildOptions, BuildStage, Emit, RuntimeLink, Scratch, ValueEncoding, run_tool,
};

pub(super) const SANITIZERS: &str = "-fsanitize=address,bounds";

pub(super) fn address_sanitizer() -> bool {
    std::env::var_os("TSLLVM_RUNTIME_ASAN").is_some_and(|value| value == "1")
}

fn heap_census() -> bool {
    std::env::var_os("TSLLVM_HEAP_CENSUS").is_some_and(|value| value == "1")
}

pub(super) fn clang() -> std::ffi::OsString {
    std::env::var_os("TSLLVM_CLANG").unwrap_or_else(|| "clang-23".into())
}

// Use the host runtime object only for ordinary executable builds. Builds
// that expose intermediate IR or select an explicit link ABI keep bitcode.
pub(super) fn separate(opts: &BuildOptions, emit: &[Emit]) -> Option<&'static [u8]> {
    #[cfg(target_os = "linux")]
    if emit == [Emit::Exe]
        && !address_sanitizer()
        && !heap_census()
        && matches!(
            (opts.runtime_link, opts.codegen.optimization),
            (
                RuntimeLink::Auto | RuntimeLink::Precompiled,
                tsllvm_backend::OptLevel::O0
            ) | (RuntimeLink::Precompiled, tsllvm_backend::OptLevel::O2)
        )
        && opts.target.is_none()
        && opts.sysroot.is_none()
        && opts.keep_temps.is_none()
        && opts.codegen.pipeline.is_none()
        && opts.codegen.arguments.is_empty()
        && opts.codegen.target_cpu.is_none()
        && opts.codegen.target_features.is_none()
        && opts.codegen.relocation_model.is_none()
        && opts.codegen.code_model.is_none()
        && !opts.codegen.flush_native_stdio
        && opts.link.linker.is_none()
        && std::env::var_os("TSLLVM_CC").is_none()
        && opts.link.inputs.is_empty()
        && !opts.link.static_link
        && opts.link.pie.is_none()
    {
        return Some(tsllvm_backend::runtime_object(opts.codegen.value_encoding));
    }
    #[cfg(not(target_os = "linux"))]
    let _ = (opts, emit);
    None
}

/// The precompiled runtime variant with the Temporal provider, when built.
pub(super) fn temporal_object(opts: &BuildOptions) -> Option<&'static [u8]> {
    #[cfg(target_os = "linux")]
    return Some(tsllvm_backend::temporal_runtime_object(
        opts.codegen.value_encoding,
    ))
    .filter(|bytes| !bytes.is_empty());
    #[cfg(not(target_os = "linux"))]
    {
        let _ = opts;
        None
    }
}

pub(super) fn bitcode(opts: &BuildOptions) -> Result<Cow<'static, [u8]>, BuildError> {
    let target = opts.target.as_deref().unwrap_or(RUNTIME_TARGET);
    let host = target == RUNTIME_TARGET && opts.sysroot.is_none();
    let sanitize = address_sanitizer();
    let census = heap_census();
    if sanitize && (!host || !cfg!(target_os = "linux")) {
        return Err(
            BuildStage::Runtime.error("TSLLVM_RUNTIME_ASAN requires the native Linux target")
        );
    }
    if census && (!host || opts.codegen.pipeline.is_some()) {
        return Err(BuildStage::Runtime
            .error("TSLLVM_HEAP_CENSUS requires the native target and default lowering pipeline"));
    }
    if host && !sanitize && !census {
        return Ok(Cow::Borrowed(opts.codegen.value_encoding.runtime()));
    }

    let clang = PathBuf::from(clang());
    let clang = if clang.components().count() > 1 {
        std::path::absolute(&clang).map_err(|e| BuildStage::Runtime.path_error(&clang, e))?
    } else {
        clang
    };
    let version = runtime_clang::version(&mut Command::new(&clang), LLVM_MAJOR)
        .map_err(|error| BuildStage::Runtime.error(error))?;
    let scratch = Scratch::in_dir(&std::env::temp_dir(), false)
        .map_err(|error| BuildStage::Runtime.error(error))?;
    for (relative, contents) in RUNTIME_SOURCES {
        let path = scratch.dir.join(relative);
        let parent = path.parent().unwrap();
        fs::create_dir_all(parent).map_err(|e| BuildStage::Runtime.path_error(parent, e))?;
        fs::write(&path, contents).map_err(|e| BuildStage::Runtime.path_error(&path, e))?;
    }

    let mut target_flags = vec![std::ffi::OsString::from(format!("--target={target}"))];
    if let Some(sysroot) = &opts.sysroot {
        let path =
            fs::canonicalize(sysroot).map_err(|e| BuildStage::Runtime.path_error(sysroot, e))?;
        if super::library::is_macho(opts) {
            target_flags.extend(["-isysroot".into(), path.into_os_string()]);
        } else {
            let mut flag = std::ffi::OsString::from("--sysroot=");
            flag.push(path);
            target_flags.push(flag);
        }
    }
    if sanitize {
        // Keep the native stack visible to the conservative root scanner.
        // ASan global registration would retain otherwise unused runtime code
        // and wrap the globals the backend specializes when linking bitcode.
        target_flags.extend([
            SANITIZERS.into(),
            "-fno-sanitize-recover=bounds".into(),
            "-fsanitize-address-use-after-return=never".into(),
            "-fno-omit-frame-pointer".into(),
            "-gline-tables-only".into(),
            "-mllvm".into(),
            "-asan-globals=0".into(),
        ]);
    }
    if census {
        target_flags.push("-DTSLLVM_HEAP_CENSUS".into());
    }
    compile_bitcode(opts, &clang, &version, &scratch, &target_flags, host)
}

fn compile_bitcode(
    opts: &BuildOptions,
    clang: &Path,
    version: &str,
    scratch: &Scratch,
    target_flags: &[std::ffi::OsString],
    host: bool,
) -> Result<Cow<'static, [u8]>, BuildError> {
    let command = || {
        let mut cmd = Command::new(clang);
        cmd.current_dir(&scratch.dir)
            .args(target_flags)
            .args(runtime_clang::FLAGS);
        cmd
    };
    let temporal = host && !TEMPORAL_BITCODE.is_empty();
    let verbose = opts.codegen.verbose;
    let encoding_flag = match opts.codegen.value_encoding {
        ValueEncoding::Nanbox => "-DTSV_USE_JSC=0",
        ValueEncoding::Jsc => "-DTSV_USE_JSC=1",
    };
    let mut key = Sha256::new();
    for field in [
        version.as_bytes(),
        clang.as_os_str().as_encoded_bytes(),
        encoding_flag.as_bytes(),
    ]
    .into_iter()
    .chain(target_flags.iter().map(|flag| flag.as_encoded_bytes()))
    .chain(runtime_clang::FLAGS.iter().map(|flag| flag.as_bytes()))
    {
        key.update(field.len().to_le_bytes());
        key.update(field);
    }
    let mut inputs = Vec::new();
    for (index, source) in runtime_clang::bitcode_sources().enumerate() {
        let input = format!("runtime-{index}.i");
        let mut preprocess = command();
        if temporal && source == "tsllvm_rt.c" {
            preprocess.args(["-DTSLLVM_WITH_TEMPORAL", "-Itemporal-capi"]);
        }
        run_tool(
            BuildStage::Runtime,
            "preprocess runtime",
            preprocess.args([
                encoding_flag,
                if host {
                    "-DTSLLVM_WITH_FAST_FLOAT"
                } else {
                    "-DTSLLVM_SCALAR_TEXT"
                },
                "-I.",
                "-E",
                source,
                "-o",
                &input,
            ]),
            verbose,
        )?;
        let path = scratch.dir.join(&input);
        let contents = fs::read(&path).map_err(|e| BuildStage::Runtime.path_error(&path, e))?;
        key.update(contents.len().to_le_bytes());
        key.update(contents);
        inputs.push(input);
    }
    let mut hex = String::with_capacity(64);
    for byte in key.finalize() {
        write!(hex, "{byte:02x}").expect("writing to a String cannot fail");
    }

    let compile = |output: &Path| {
        let mut units = Vec::new();
        for input in &inputs {
            let unit = scratch.dir.join(input).with_extension("bc");
            run_tool(
                BuildStage::Runtime,
                "compile runtime bitcode",
                command().args(["-emit-llvm", "-c", input, "-o"]).arg(&unit),
                verbose,
            )?;
            units.push(unit);
        }
        tsllvm_backend::link_runtime(&units, output)
            .map_err(|error| BuildStage::Runtime.error(error))
    };

    let Some(cache) = cache_dir() else {
        let bc = scratch.dir.join("runtime.bc");
        compile(&bc)?;
        return fs::read(&bc)
            .map(Cow::Owned)
            .map_err(|e| BuildStage::Runtime.path_error(&bc, e));
    };
    fs::create_dir_all(&cache).map_err(|e| BuildStage::Runtime.path_error(&cache, e))?;
    let bc = cache.join(format!("{hex}.bc"));
    let lock_path = cache.join(format!("{hex}.lock"));
    let lock = OpenOptions::new()
        .create(true)
        .truncate(false)
        .write(true)
        .open(&lock_path)
        .map_err(|e| BuildStage::Runtime.path_error(&lock_path, e))?;
    lock.lock()
        .map_err(|e| BuildStage::Runtime.path_error(&lock_path, e))?;
    match fs::read(&bc) {
        Ok(bytes) => {
            if verbose {
                eprintln!("tsllvm: reuse runtime bitcode {}", bc.display());
            }
            return Ok(Cow::Owned(bytes));
        }
        Err(e) if e.kind() == io::ErrorKind::NotFound => {}
        Err(e) => return Err(BuildStage::Runtime.path_error(&bc, e)),
    }
    let publish =
        Scratch::in_dir(&cache, false).map_err(|error| BuildStage::Runtime.error(error))?;
    let staging = publish.dir.join("runtime.bc");
    compile(&staging)?;
    let bytes = fs::read(&staging).map_err(|e| BuildStage::Runtime.path_error(&staging, e))?;
    fs::rename(&staging, &bc).map_err(|e| BuildStage::Runtime.path_error(&bc, e))?;
    Ok(Cow::Owned(bytes))
}

pub(super) fn cache_dir() -> Option<PathBuf> {
    std::env::var_os("XDG_CACHE_HOME")
        .map(PathBuf::from)
        .filter(|p| p.is_absolute())
        .or_else(|| {
            std::env::home_dir()
                .filter(|path| path.is_absolute())
                .map(|path| path.join(".cache"))
        })
        .map(|path| path.join("tsllvm/runtime-v1"))
}
