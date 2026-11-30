//! Build stages and the native linker driver.

use std::ffi::{OsStr, OsString};
use std::io;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::sync::atomic::{AtomicUsize, Ordering};
pub use tsllvm_backend::ValueEncoding;
use tsllvm_backend::{CompileOptions, Outputs, RUNTIME_TARGET};

/// A private directory removed when the build or run finishes.
pub struct Scratch {
    pub dir: PathBuf,
}

impl Scratch {
    pub fn new() -> Result<Self, String> {
        static NEXT: AtomicUsize = AtomicUsize::new(0);
        let root = std::env::temp_dir();
        let mut create = std::fs::DirBuilder::new();
        #[cfg(unix)]
        {
            use std::os::unix::fs::DirBuilderExt;
            create.mode(0o700);
        }
        loop {
            let id = NEXT.fetch_add(1, Ordering::Relaxed);
            let dir = root.join(format!("tsllvm-{}-{id}", std::process::id()));
            match create.create(&dir) {
                Ok(()) => return Ok(Self { dir }),
                Err(e) if e.kind() == io::ErrorKind::AlreadyExists => {}
                Err(e) => return Err(format!("{}: {e}", dir.display())),
            }
        }
    }
}

impl Drop for Scratch {
    fn drop(&mut self) {
        let _ = std::fs::remove_dir_all(&self.dir);
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub enum Emit {
    Dyn,
    MlirLlvm,
    LlvmIr,
    LlvmBc,
    Asm,
    Obj,
    Exe,
}

impl Emit {
    pub fn parse(name: &str) -> Result<Self, String> {
        match name {
            "dyn" => Ok(Self::Dyn),
            "mlir-llvm" => Ok(Self::MlirLlvm),
            "llvm-ir" => Ok(Self::LlvmIr),
            "llvm-bc" => Ok(Self::LlvmBc),
            "asm" => Ok(Self::Asm),
            "obj" => Ok(Self::Obj),
            "exe" => Ok(Self::Exe),
            _ => Err(format!("unknown emission kind: {name}")),
        }
    }

    fn suffix(self) -> &'static str {
        match self {
            Self::Dyn => ".mlir",
            Self::MlirLlvm => ".llvm.mlir",
            Self::LlvmIr => ".ll",
            Self::LlvmBc => ".bc",
            Self::Asm => ".s",
            Self::Obj => ".o",
            Self::Exe => ".exe",
        }
    }

    fn filename(self, base: &OsStr) -> PathBuf {
        let mut name = OsString::from(base);
        name.push(self.suffix());
        name.into()
    }
}

#[derive(Default)]
pub enum Kind {
    #[default]
    Exe,
    Obj,
}

impl Kind {
    fn artifact(&self) -> Emit {
        match self {
            Self::Exe => Emit::Exe,
            Self::Obj => Emit::Obj,
        }
    }
}

#[derive(Default)]
pub struct BuildOptions {
    pub kind: Kind,
    pub script: bool,
    pub emit: Vec<Emit>,
    pub keep_temps: Option<PathBuf>,
    pub target: Option<String>,
    pub sysroot: Option<PathBuf>,
    pub codegen: CompileOptions,
    pub link: LinkOptions,
}

#[derive(Default)]
pub struct LinkOptions {
    pub linker: Option<PathBuf>,
    /// Arguments added after the generated object, in command-line order.
    pub inputs: Vec<String>,
    pub static_link: bool,
    pub pie: Option<bool>,
    pub strip: bool,
}

fn write(path: &Path, data: &str) -> Result<(), String> {
    std::fs::write(path, data).map_err(|e| format!("{}: {e}", path.display()))
}

fn copy(from: &Path, to: &Path) -> Result<(), String> {
    if to == Path::new("-") {
        let mut src = std::fs::File::open(from).map_err(|e| format!("{}: {e}", from.display()))?;
        io::copy(&mut src, &mut io::stdout().lock()).map_err(|e| format!("stdout: {e}"))?;
    } else {
        std::fs::copy(from, to).map_err(|e| format!("{}: {e}", to.display()))?;
    }
    Ok(())
}

fn output_path(path: &Path) -> io::Result<PathBuf> {
    std::fs::canonicalize(path).or_else(|_| std::path::absolute(path))
}

/// Compile the requested artifacts. An explicit emit list controls which
/// files are published. Object code for an executable is an intermediate.
pub fn build(input: &Path, output: Option<&Path>, opts: &BuildOptions) -> Result<(), String> {
    let default = [opts.kind.artifact()];
    let emit = if opts.emit.is_empty() {
        &default[..]
    } else {
        &opts.emit
    };
    let last = *emit.iter().max().expect("at least one artifact");
    let base = output
        .map(Path::as_os_str)
        .or_else(|| input.file_stem())
        .ok_or("the input has no filename")?;
    let destinations: Vec<_> = emit
        .iter()
        .map(|&kind| {
            let dest = match output {
                Some(path) if emit.len() == 1 => path.to_path_buf(),
                _ => kind.filename(base),
            };
            (kind, dest)
        })
        .collect();
    if output == Some(Path::new("-")) && (emit.len() != 1 || last == Emit::Exe) {
        return Err("-o - requires a single non-executable artifact".into());
    }

    let snapshots: Vec<_> = opts
        .keep_temps
        .iter()
        .flat_map(|dir| {
            [Emit::Dyn, Emit::MlirLlvm, Emit::LlvmIr, Emit::Obj]
                .into_iter()
                .filter(move |&kind| last >= kind)
                .map(|kind| (kind, dir.join(kind.filename(OsStr::new("program")))))
        })
        .collect();

    let source_path =
        std::fs::canonicalize(input).map_err(|e| format!("{}: {e}", input.display()))?;
    for (_, dest) in destinations.iter().chain(&snapshots) {
        if dest != Path::new("-") && output_path(dest).is_ok_and(|path| path == source_path) {
            return Err(format!(
                "output would overwrite the input: {}",
                dest.display()
            ));
        }
    }
    for (kind, dest) in &destinations {
        if snapshots.iter().any(|(snapshot_kind, snapshot)| {
            kind != snapshot_kind
                && dest != Path::new("-")
                && output_path(dest).is_ok_and(|d| output_path(snapshot).is_ok_and(|s| s == d))
        }) {
            return Err(format!(
                "output conflicts with --keep-temps: {}",
                dest.display()
            ));
        }
    }

    let source = std::fs::read_to_string(input).map_err(|e| format!("{}: {e}", input.display()))?;
    let scratch = Scratch::new()?;
    let artifact = |kind: Emit| scratch.dir.join(kind.filename(OsStr::new("program")));
    let needed = |kind| emit.contains(&kind) || snapshots.iter().any(|(k, _)| *k == kind);
    if opts.codegen.verbose {
        eprintln!("tsllvm: compile {} to dyn MLIR", input.display());
    }
    let mlir = if opts.script {
        crate::compile_script_to_mlir(input, &source)
    } else {
        crate::compile_file_to_mlir(input, &source)
    }
    .map_err(|errs| errs.join("\n"))?;
    if needed(Emit::Dyn) {
        write(&artifact(Emit::Dyn), &mlir)?;
    }

    let result = (|| {
        if last >= Emit::MlirLlvm {
            let lowered_mlir = needed(Emit::MlirLlvm).then(|| artifact(Emit::MlirLlvm));
            let llvm_ir = needed(Emit::LlvmIr).then(|| artifact(Emit::LlvmIr));
            let bitcode = needed(Emit::LlvmBc).then(|| artifact(Emit::LlvmBc));
            let assembly = needed(Emit::Asm).then(|| artifact(Emit::Asm));
            // An MLIR-only build still requests a lowered artifact.
            let object = (last >= Emit::Obj).then(|| artifact(Emit::Obj));
            let runtime = if last >= Emit::LlvmIr {
                runtime_bitcode(opts, &scratch)?
            } else {
                std::borrow::Cow::Borrowed(&[][..])
            };
            let mut codegen = opts.codegen.clone();
            codegen.flush_native_stdio |= !opts.link.inputs.is_empty();
            tsllvm_backend::compile(
                &mlir,
                &runtime,
                &codegen,
                Outputs {
                    lowered_mlir: lowered_mlir.as_deref(),
                    llvm_ir: llvm_ir.as_deref(),
                    bitcode: bitcode.as_deref(),
                    assembly: assembly.as_deref(),
                    object: object.as_deref(),
                },
            )?;
        }
        if last == Emit::Exe {
            link(opts, &artifact(Emit::Obj), &artifact(Emit::Exe))?;
        }
        Ok::<(), String>(())
    })();

    // Keep completed intermediate stages even when a later stage fails.
    let saved = (|| {
        if let Some(dir) = &opts.keep_temps {
            std::fs::create_dir_all(dir).map_err(|e| format!("{}: {e}", dir.display()))?;
        }
        for (kind, dest) in &snapshots {
            let src = artifact(*kind);
            if src.is_file() {
                // A keep directory named "-" is a regular directory.
                copy(&src, dest)?;
            }
        }
        Ok::<(), String>(())
    })();
    result?;
    saved?;
    for (kind, dest) in destinations {
        copy(&artifact(kind), &dest)?;
    }
    Ok(())
}

fn run_tool(stage: &str, cmd: &mut Command, verbose: bool) -> Result<(), String> {
    if verbose {
        eprintln!("tsllvm: {stage}: {cmd:?}");
    }
    let out = cmd
        .output()
        .map_err(|e| format!("{stage}: {:?}: {e}", cmd.get_program()))?;
    if !out.status.success() {
        return Err(format!(
            "{stage} failed ({}):\n{}{}",
            out.status,
            String::from_utf8_lossy(&out.stdout),
            String::from_utf8_lossy(&out.stderr)
        ));
    }
    if !out.stderr.is_empty() {
        eprint!("{}", String::from_utf8_lossy(&out.stderr));
    }
    Ok(())
}

fn runtime_bitcode(
    opts: &BuildOptions,
    scratch: &Scratch,
) -> Result<std::borrow::Cow<'static, [u8]>, String> {
    let target = opts.target.as_deref().unwrap_or(RUNTIME_TARGET);
    if target == RUNTIME_TARGET && opts.sysroot.is_none() {
        return Ok(std::borrow::Cow::Borrowed(
            opts.codegen.value_encoding.runtime(),
        ));
    }
    let source = scratch.dir.join("tsllvm_rt.c");
    let bc = scratch.dir.join("tsllvm_rt.bc");
    write(
        &scratch.dir.join("tsllvm_string_concat.inc"),
        include_str!("../../../runtime/tsllvm_string_concat.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_objects.h"),
        include_str!("../../../runtime/tsllvm_objects.h"),
    )?;
    write(
        &scratch.dir.join("tsllvm_descriptors.h"),
        include_str!("../../../runtime/tsllvm_descriptors.h"),
    )?;
    write(
        &scratch.dir.join("tsllvm_inspect_object.h"),
        include_str!("../../../runtime/tsllvm_inspect_object.h"),
    )?;
    write(
        &scratch.dir.join("tsllvm_classes.c"),
        include_str!("../../../runtime/tsllvm_classes.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_binding.c"),
        include_str!("../../../runtime/tsllvm_binding.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_array_elements.h"),
        include_str!("../../../runtime/tsllvm_array_elements.h"),
    )?;
    write(
        &scratch.dir.join("tsllvm_array_methods.h"),
        include_str!("../../../runtime/tsllvm_array_methods.h"),
    )?;
    write(
        &scratch.dir.join("tsllvm_iterators.c"),
        include_str!("../../../runtime/tsllvm_iterators.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_generators.c"),
        include_str!("../../../runtime/tsllvm_generators.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_dispatch.c"),
        include_str!("../../../runtime/tsllvm_dispatch.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_promises.c"),
        include_str!("../../../runtime/tsllvm_promises.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_promise_combinators.c"),
        include_str!("../../../runtime/tsllvm_promise_combinators.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_async_generators.c"),
        include_str!("../../../runtime/tsllvm_async_generators.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_async_iterators.c"),
        include_str!("../../../runtime/tsllvm_async_iterators.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_async_frames.c"),
        include_str!("../../../runtime/tsllvm_async_frames.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_async_host.c"),
        include_str!("../../../runtime/tsllvm_async_host.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_timers.c"),
        include_str!("../../../runtime/tsllvm_timers.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_dynamic_import.c"),
        include_str!("../../../runtime/tsllvm_dynamic_import.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_array_sort.h"),
        include_str!("../../../runtime/tsllvm_array_sort.h"),
    )?;
    write(
        &scratch.dir.join("tsllvm_regexp.c"),
        include_str!("../../../runtime/tsllvm_regexp.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_regexp_case.inc"),
        include_str!("../../../runtime/tsllvm_regexp_case.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_regexp_protocol.inc"),
        include_str!("../../../runtime/tsllvm_regexp_protocol.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_collections.c"),
        include_str!("../../../runtime/tsllvm_collections.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_ordered_hash.h"),
        include_str!("../../../runtime/tsllvm_ordered_hash.h"),
    )?;
    write(
        &scratch.dir.join("tsllvm_json.c"),
        include_str!("../../../runtime/tsllvm_json.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_json_stringify.c"),
        include_str!("../../../runtime/tsllvm_json_stringify.c"),
    )?;
    write(&source, include_str!("../../../runtime/tsllvm_rt.c"))?;
    write(
        &scratch.dir.join("tsllvm_date.c"),
        include_str!("../../../runtime/tsllvm_date.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_bigint.c"),
        include_str!("../../../runtime/tsllvm_bigint.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_bigint_builtins.c"),
        include_str!("../../../runtime/tsllvm_bigint_builtins.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_binary.h"),
        include_str!("../../../runtime/tsllvm_binary.h"),
    )?;
    write(
        &scratch.dir.join("tsllvm_binary.c"),
        include_str!("../../../runtime/tsllvm_binary.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_typed_array_methods.c"),
        include_str!("../../../runtime/tsllvm_typed_array_methods.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_uint8_codec.c"),
        include_str!("../../../runtime/tsllvm_uint8_codec.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_rt.h"),
        include_str!("../../../runtime/tsllvm_rt.h"),
    )?;

    write(
        &scratch.dir.join("tsllvm_value.h"),
        include_str!("../../../runtime/tsllvm_value.h"),
    )?;
    write(
        &scratch.dir.join("tsllvm_console.h"),
        include_str!("../../../runtime/tsllvm_console.h"),
    )?;
    write(
        &scratch.dir.join("tsllvm_console.inc"),
        include_str!("../../../runtime/tsllvm_console.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_intrinsics.inc"),
        include_str!("../../../runtime/tsllvm_intrinsics.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_intrinsics.def"),
        include_str!("../../../runtime/tsllvm_intrinsics.def"),
    )?;
    write(
        &scratch.dir.join("tsllvm_core_builtins.inc"),
        include_str!("../../../runtime/tsllvm_core_builtins.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_number_builtins.inc"),
        include_str!("../../../runtime/tsllvm_number_builtins.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_string_builtins.inc"),
        include_str!("../../../runtime/tsllvm_string_builtins.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_unicode_case.inc"),
        include_str!("../../../runtime/tsllvm_unicode_case.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_symbol_builtins.inc"),
        include_str!("../../../runtime/tsllvm_symbol_builtins.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_reflect.inc"),
        include_str!("../../../runtime/tsllvm_reflect.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_function_builtins.inc"),
        include_str!("../../../runtime/tsllvm_function_builtins.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_object_builtins.inc"),
        include_str!("../../../runtime/tsllvm_object_builtins.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_intrinsic_array_results.inc"),
        include_str!("../../../runtime/tsllvm_intrinsic_array_results.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_intrinsic_ids.h"),
        include_str!("../../../runtime/tsllvm_intrinsic_ids.h"),
    )?;
    write(
        &scratch.dir.join("tsllvm_fdlibm.inc"),
        include_str!("../../../runtime/tsllvm_fdlibm.inc"),
    )?;
    write(
        &scratch.dir.join("tsllvm_math.c"),
        include_str!("../../../runtime/tsllvm_math.c"),
    )?;
    write(
        &scratch.dir.join("tsllvm_math.h"),
        include_str!("../../../runtime/tsllvm_math.h"),
    )?;
    let clang = std::env::var_os("TSLLVM_CLANG").unwrap_or_else(|| "clang-23".into());
    let mut cmd = Command::new(clang);
    cmd.arg(format!("--target={target}"));
    if let Some(root) = &opts.sysroot {
        cmd.arg("--sysroot").arg(root);
    }
    cmd.args(["-O2", "-ffp-contract=off", "-emit-llvm", "-c"])
        .arg(match opts.codegen.value_encoding {
            ValueEncoding::Nanbox => "-DTSV_USE_JSC=0",
            ValueEncoding::Jsc => "-DTSV_USE_JSC=1",
        })
        .arg(source)
        .arg("-o")
        .arg(&bc);
    run_tool("compile runtime bitcode", &mut cmd, opts.codegen.verbose)?;
    std::fs::read(&bc)
        .map(std::borrow::Cow::Owned)
        .map_err(|e| format!("{}: {e}", bc.display()))
}

fn link(opts: &BuildOptions, obj: &Path, output: &Path) -> Result<(), String> {
    let link = &opts.link;
    let linker = link
        .linker
        .as_ref()
        .map(|path| path.as_os_str().to_owned())
        .or_else(|| std::env::var_os("TSLLVM_CC"));
    if linker.is_none() && opts.target.as_deref().is_some_and(|t| t != RUNTIME_TARGET) {
        return Err("linking an explicit foreign target requires --linker or TSLLVM_CC".into());
    }
    let mut cmd = Command::new(linker.unwrap_or_else(|| "cc".into()));
    if let Some(root) = &opts.sysroot {
        cmd.arg("--sysroot").arg(root);
    }
    match (link.static_link, link.pie) {
        (true, Some(true)) => {
            cmd.arg("-static-pie");
        }
        (true, _) => {
            cmd.arg("-static");
        }
        (false, Some(true)) => {
            cmd.arg("-pie");
        }
        (false, Some(false)) => {
            cmd.arg("-no-pie");
        }
        (false, None) => {}
    }
    if opts.codegen.sections {
        cmd.arg("-Wl,--gc-sections");
    }
    if link.strip {
        cmd.arg("-s");
    }
    cmd.arg(obj)
        .args(&link.inputs)
        .arg("-lm")
        .arg("-o")
        .arg(output);
    run_tool("link", &mut cmd, opts.codegen.verbose)
}
