use std::borrow::Cow;
use std::fmt::Write as _;
use std::fs::{self, OpenOptions};
use std::io;
use std::path::{Path, PathBuf};
use std::process::Command;

use sha2::{Digest, Sha256};
use tsllvm_backend::{LLVM_MAJOR, RUNTIME_SOURCES, RUNTIME_TARGET, runtime_clang};

use super::{BuildOptions, Scratch, ValueEncoding, run_tool};

pub(super) fn bitcode(opts: &BuildOptions) -> Result<Cow<'static, [u8]>, String> {
    let target = opts.target.as_deref().unwrap_or(RUNTIME_TARGET);
    if target == RUNTIME_TARGET && opts.sysroot.is_none() {
        return Ok(Cow::Borrowed(opts.codegen.value_encoding.runtime()));
    }

    let clang = std::env::var_os("TSLLVM_CLANG").unwrap_or_else(|| "clang-23".into());
    let clang = PathBuf::from(clang);
    let clang = if clang.components().count() > 1 {
        std::path::absolute(&clang).map_err(|e| format!("{}: {e}", clang.display()))?
    } else {
        clang
    };
    let version = runtime_clang::version(&mut Command::new(&clang), LLVM_MAJOR)?;
    let scratch = Scratch::new()?;
    for (relative, contents) in RUNTIME_SOURCES {
        let path = scratch.dir.join(relative);
        let parent = path.parent().unwrap();
        fs::create_dir_all(parent).map_err(|e| format!("{}: {e}", parent.display()))?;
        fs::write(&path, contents).map_err(|e| format!("{}: {e}", path.display()))?;
    }

    let mut target_flags = vec![std::ffi::OsString::from(format!("--target={target}"))];
    if let Some(sysroot) = &opts.sysroot {
        let path = fs::canonicalize(sysroot).map_err(|e| format!("{}: {e}", sysroot.display()))?;
        if super::library::is_macho(opts) {
            target_flags.extend(["-isysroot".into(), path.into_os_string()]);
        } else {
            let mut flag = std::ffi::OsString::from("--sysroot=");
            flag.push(path);
            target_flags.push(flag);
        }
    }
    foreign_bitcode(opts, &clang, &version, &scratch, &target_flags)
}

fn foreign_bitcode(
    opts: &BuildOptions,
    clang: &Path,
    version: &str,
    scratch: &Scratch,
    target_flags: &[std::ffi::OsString],
) -> Result<Cow<'static, [u8]>, String> {
    let command = || {
        let mut cmd = Command::new(clang);
        cmd.current_dir(&scratch.dir)
            .args(target_flags)
            .args(runtime_clang::FLAGS);
        cmd
    };
    let verbose = opts.codegen.verbose;
    let encoding_flag = match opts.codegen.value_encoding {
        ValueEncoding::Nanbox => "-DTSV_USE_JSC=0",
        ValueEncoding::Jsc => "-DTSV_USE_JSC=1",
    };
    let preprocessed = scratch.dir.join("runtime.i");
    let decimal_preprocessed = scratch.dir.join("decimal.ii");
    run_tool(
        "preprocess runtime",
        command().args([encoding_flag, "-I.", "-E", "tsllvm_rt.c", "-o", "runtime.i"]),
        verbose,
    )?;
    run_tool(
        "preprocess decimal converter",
        command().args(runtime_clang::DECIMAL_FLAGS).args([
            "-stdlib=libc++",
            "-I.",
            "-E",
            "tsllvm_decimal.cpp",
            "-o",
            "decimal.ii",
        ]),
        verbose,
    )?;

    let path_error = |path: &Path, e| format!("{}: {e}", path.display());
    let mut key = Sha256::new();
    for field in [
        version.as_bytes(),
        clang.as_os_str().as_encoded_bytes(),
        encoding_flag.as_bytes(),
    ]
    .into_iter()
    .chain(target_flags.iter().map(|flag| flag.as_encoded_bytes()))
    .chain(runtime_clang::FLAGS.iter().map(|flag| flag.as_bytes()))
    .chain(
        runtime_clang::DECIMAL_FLAGS
            .iter()
            .map(|flag| flag.as_bytes()),
    ) {
        key.update(field.len().to_le_bytes());
        key.update(field);
    }
    for path in [&preprocessed, &decimal_preprocessed] {
        let bytes = fs::read(path).map_err(|e| path_error(path, e))?;
        key.update(bytes.len().to_le_bytes());
        key.update(bytes);
    }
    let mut hex = String::with_capacity(64);
    for byte in key.finalize() {
        write!(hex, "{byte:02x}").expect("writing to a String cannot fail");
    }

    let compile = |output: &Path| {
        run_tool(
            "compile runtime bitcode",
            command().args(["-emit-llvm", "-c", "runtime.i", "-o", "runtime-c.bc"]),
            verbose,
        )?;
        run_tool(
            "compile decimal converter bitcode",
            command().args(runtime_clang::DECIMAL_FLAGS).args([
                "-emit-llvm",
                "-c",
                "decimal.ii",
                "-o",
                "decimal.bc",
            ]),
            verbose,
        )?;
        run_tool(
            "link runtime bitcode",
            Command::new(runtime_clang::llvm_link(clang, LLVM_MAJOR))
                .current_dir(&scratch.dir)
                .args(["runtime-c.bc", "decimal.bc", "-o"])
                .arg(output),
            verbose,
        )
    };

    let Some(cache) = cache_dir() else {
        let bc = scratch.dir.join("runtime.bc");
        compile(&bc)?;
        return fs::read(&bc)
            .map(Cow::Owned)
            .map_err(|e| path_error(&bc, e));
    };
    fs::create_dir_all(&cache).map_err(|e| path_error(&cache, e))?;
    let bc = cache.join(format!("{hex}.bc"));
    let lock_path = cache.join(format!("{hex}.lock"));
    let lock = OpenOptions::new()
        .create(true)
        .truncate(false)
        .write(true)
        .open(&lock_path)
        .map_err(|e| path_error(&lock_path, e))?;
    lock.lock().map_err(|e| path_error(&lock_path, e))?;
    match fs::read(&bc) {
        Ok(bytes) => {
            if verbose {
                eprintln!("tsllvm: reuse runtime bitcode {}", bc.display());
            }
            return Ok(Cow::Owned(bytes));
        }
        Err(e) if e.kind() == io::ErrorKind::NotFound => {}
        Err(e) => return Err(path_error(&bc, e)),
    }
    let publish = Scratch::in_dir(&cache, false)?;
    let staging = publish.dir.join("runtime.bc");
    compile(&staging)?;
    let bytes = fs::read(&staging).map_err(|e| path_error(&staging, e))?;
    fs::rename(&staging, &bc).map_err(|e| path_error(&bc, e))?;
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
