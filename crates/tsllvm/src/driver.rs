//! Build stages and the native linker driver.

mod intl;
mod library;
mod regexp;
mod runtime;

use std::ffi::{OsStr, OsString};
use std::io;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::sync::atomic::{AtomicUsize, Ordering};
pub use tsllvm_backend::ValueEncoding;
use tsllvm_backend::{CompileOptions, DebugInfo, NativeRequirements, Outputs, RUNTIME_TARGET};

/// A private directory removed when the build or run finishes.
pub struct Scratch {
    dir: PathBuf,
    keep: bool,
}

impl Scratch {
    pub fn new() -> Result<Self, String> {
        Self::in_dir(&std::env::temp_dir(), false)
    }

    pub fn path(&self) -> &Path {
        &self.dir
    }

    fn in_dir(root: &Path, keep: bool) -> Result<Self, String> {
        static NEXT: AtomicUsize = AtomicUsize::new(0);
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
                Ok(()) => return Ok(Self { dir, keep }),
                Err(e) if e.kind() == io::ErrorKind::AlreadyExists => {}
                Err(e) => return Err(format!("{}: {e}", dir.display())),
            }
        }
    }
}

impl Drop for Scratch {
    fn drop(&mut self) {
        if !self.keep {
            let _ = std::fs::remove_dir_all(&self.dir);
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub enum Emit {
    Tokens,
    Ast,
    Dyn,
    Header,
    MlirLlvm,
    LlvmIr,
    LlvmBc,
    Asm,
    Obj,
    Exe,
    Staticlib,
    Dylib,
}

impl Emit {
    pub fn parse(name: &str) -> Result<Self, String> {
        match name {
            "tokens" => Ok(Self::Tokens),
            "ast" => Ok(Self::Ast),
            "dyn" => Ok(Self::Dyn),
            "h" => Ok(Self::Header),
            "mlir-llvm" => Ok(Self::MlirLlvm),
            "llvm-ir" => Ok(Self::LlvmIr),
            "llvm-bc" | "bc" => Ok(Self::LlvmBc),
            "asm" => Ok(Self::Asm),
            "obj" | "object" => Ok(Self::Obj),
            "exe" => Ok(Self::Exe),
            "staticlib" => Ok(Self::Staticlib),
            "dylib" | "cdylib" => Ok(Self::Dylib),
            _ => Err(format!("unknown emission kind: {name}")),
        }
    }

    fn suffix(self, macho: bool) -> &'static str {
        match self {
            Self::Tokens => ".tokens.json",
            Self::Ast => ".ast.json",
            Self::Dyn => ".mlir",
            Self::Header => ".h",
            Self::MlirLlvm => ".llvm.mlir",
            Self::LlvmIr => ".ll",
            Self::LlvmBc => ".bc",
            Self::Asm => ".s",
            Self::Obj => ".o",
            Self::Exe => ".exe",
            Self::Staticlib => ".a",
            Self::Dylib if macho => ".dylib",
            Self::Dylib => ".so",
        }
    }

    fn filename(self, base: &OsStr, macho: bool) -> PathBuf {
        let mut name = OsString::from(base);
        name.push(self.suffix(macho));
        name.into()
    }
}

#[derive(Clone, Copy, Default, PartialEq, Eq)]
pub enum Kind {
    #[default]
    Exe,
    Obj,
    Staticlib,
    Dylib,
}

impl Kind {
    fn artifact(&self) -> Emit {
        match self {
            Self::Exe => Emit::Exe,
            Self::Obj => Emit::Obj,
            Self::Staticlib => Emit::Staticlib,
            Self::Dylib => Emit::Dylib,
        }
    }

    fn is_library(self) -> bool {
        matches!(self, Self::Staticlib | Self::Dylib)
    }
}

#[derive(Clone, Copy, Default, PartialEq, Eq)]
pub enum RuntimeLink {
    #[default]
    Auto,
    Bitcode,
    Precompiled,
}

#[derive(Default)]
pub struct BuildOptions {
    pub kind: Kind,
    pub runtime_link: RuntimeLink,
    pub script: bool,
    pub test262_host: bool,
    pub print_size: bool,
    pub emit: Vec<Emit>,
    pub keep_temps: Option<PathBuf>,
    pub target: Option<String>,
    pub sysroot: Option<PathBuf>,
    pub codegen: CompileOptions,
    pub intl_locales: Option<String>,
    pub link: LinkOptions,
}

#[derive(Default)]
pub struct LinkOptions {
    pub linker: Option<PathBuf>,
    pub archiver: Option<PathBuf>,
    pub ffi_paths: Vec<String>,
    /// Arguments added after the generated object, in command-line order.
    pub inputs: Vec<String>,
    pub static_link: bool,
    pub pie: Option<bool>,
    pub strip: bool,
}

// Use the host runtime object only for ordinary executable builds. Builds
// that expose intermediate IR or select an explicit link ABI keep bitcode.
fn separate_runtime(opts: &BuildOptions, emit: &[Emit]) -> Option<&'static [u8]> {
    #[cfg(target_os = "linux")]
    if emit == [Emit::Exe]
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

fn write(path: &Path, data: &str) -> Result<(), String> {
    std::fs::write(path, data).map_err(|e| format!("{}: {e}", path.display()))
}

fn copy(from: &Path, to: &Path) -> Result<(), String> {
    if to == Path::new("-") {
        let mut src = std::fs::File::open(from).map_err(|e| format!("{}: {e}", from.display()))?;
        io::copy(&mut src, &mut io::stdout().lock()).map_err(|e| format!("stdout: {e}"))?;
    } else {
        let parent = to.parent().filter(|path| !path.as_os_str().is_empty());
        let stage = Scratch::in_dir(parent.unwrap_or(Path::new(".")), false)?;
        let staged = stage.path().join("artifact");
        std::fs::copy(from, &staged).map_err(|e| format!("{}: {e}", to.display()))?;
        std::fs::rename(&staged, to).map_err(|e| format!("{}: {e}", to.display()))?;
    }
    Ok(())
}

fn output_path(path: &Path) -> io::Result<PathBuf> {
    std::fs::canonicalize(path).or_else(|_| std::path::absolute(path))
}

#[derive(Debug)]
pub struct BuildError {
    pub status: u8,
    pub message: String,
}

impl BuildError {
    fn usage(message: impl Into<String>) -> Self {
        Self {
            status: 2,
            message: format!("error[TSL0001]: {}", message.into()),
        }
    }

    fn failed(code: &str, stage: &str, message: String) -> Self {
        Self {
            status: 1,
            message: format!("error[{code}]: {stage}: {message}"),
        }
    }
}

impl From<String> for BuildError {
    fn from(message: String) -> Self {
        Self {
            status: 2,
            message: format!("error[TSL0002]: {message}"),
        }
    }
}

#[derive(Default)]
pub struct BuildTimings {
    pub frontend: u64,
    pub runtime_prepare: u64,
    pub backend: tsllvm_backend::PhaseTimings,
    pub system_link: u64,
}

fn frontend_error(input: &Path, errors: Vec<String>) -> BuildError {
    BuildError {
        status: 1,
        message: if errors.is_empty() {
            format!("{}: error[TSL1001]: parsing failed", input.display())
        } else {
            errors.join("\n")
        },
    }
}

fn timed<T>(elapsed: Option<&mut u64>, f: impl FnOnce() -> T) -> T {
    let Some(elapsed) = elapsed else { return f() };
    let start = std::time::Instant::now();
    let result = f();
    *elapsed = start.elapsed().as_nanos() as u64;
    result
}

/// Compile the requested artifacts. An explicit emit list controls which
/// files are published. Object code for an executable is an intermediate.
pub fn build(input: &Path, output: Option<&Path>, opts: &BuildOptions) -> Result<(), BuildError> {
    build_timed(input, output, opts, None)
}

pub fn build_timed(
    input: &Path,
    output: Option<&Path>,
    opts: &BuildOptions,
    mut timings: Option<&mut BuildTimings>,
) -> Result<(), BuildError> {
    let primary = opts.kind.artifact();
    let default = [primary];
    let is_library = opts.kind.is_library();
    let emit = if opts.emit.is_empty() {
        &default[..]
    } else {
        &opts.emit
    };
    if is_library {
        library::validate(opts)?;
    }
    if opts.link.archiver.is_some() && opts.kind != Kind::Staticlib {
        return Err(BuildError::usage("--archiver requires --kind=staticlib"));
    }
    if emit.iter().any(|kind| match kind {
        Emit::Header => !is_library,
        Emit::Exe => is_library,
        Emit::Staticlib | Emit::Dylib => *kind != primary,
        _ => false,
    }) {
        return Err(BuildError::usage(
            "requested --emit is incompatible with --kind",
        ));
    }
    let runtime_object = separate_runtime(opts, emit);
    if opts.runtime_link == RuntimeLink::Precompiled && runtime_object.is_none() {
        return Err(BuildError::usage(
            "--runtime-link=precompiled requires an ordinary Linux host executable build at -O0 or -O2",
        ));
    }
    let last = *emit.iter().max().expect("at least one artifact");
    let macho = library::is_macho(opts);
    if emit.contains(&Emit::Exe) && macho && opts.link.static_link {
        return Err(BuildError::usage(
            "macOS executable linking requires libSystem; --static is unavailable",
        ));
    }
    let stem = input
        .file_stem()
        .ok_or_else(|| BuildError::usage("the input has no filename"))?;
    let mut lib_base = OsString::from("lib");
    lib_base.push(stem);
    let base = output
        .map(Path::as_os_str)
        .unwrap_or(if is_library { &lib_base } else { stem });
    let mut destinations: Vec<_> = emit
        .iter()
        .map(|&kind| {
            let dest = match output {
                Some(path) if emit.len() == 1 => path.to_path_buf(),
                _ => kind.filename(base, macho),
            };
            (kind, dest)
        })
        .collect();
    if output == Some(Path::new("-")) && (emit.len() != 1 || last >= Emit::Exe) {
        return Err(BuildError::usage(
            "-o - requires a single non-linked artifact",
        ));
    }
    if is_library && emit.contains(&primary) && !emit.contains(&Emit::Header) {
        let library_path = &destinations
            .iter()
            .find(|(kind, _)| *kind == primary)
            .unwrap()
            .1;
        let header = library_path.with_extension("h");
        if header == *library_path {
            return Err(BuildError::usage(
                "library and header output paths would collide",
            ));
        }
        destinations.push((Emit::Header, header));
    }

    let source_path =
        std::fs::canonicalize(input).map_err(|e| format!("{}: {e}", input.display()))?;
    for (_, dest) in &destinations {
        if dest != Path::new("-") && output_path(dest).is_ok_and(|path| path == source_path) {
            return Err(BuildError::usage(format!(
                "output would overwrite the input: {}",
                dest.display()
            )));
        }
    }
    let source = std::fs::read_to_string(input).map_err(|e| format!("{}: {e}", input.display()))?;
    let scratch = if let Some(root) = &opts.keep_temps {
        std::fs::create_dir_all(root).map_err(|e| format!("{}: {e}", root.display()))?;
        let scratch = Scratch::in_dir(root, true)?;
        eprintln!("tsllvm: keeping intermediates in {}", scratch.dir.display());
        scratch
    } else {
        Scratch::new()?
    };
    let artifact = |kind: Emit| {
        scratch
            .dir
            .join(kind.filename(OsStr::new("program"), macho))
    };
    let needed = |kind| {
        emit.contains(&kind)
            || (scratch.keep
                && last >= kind
                && matches!(kind, Emit::Dyn | Emit::MlirLlvm | Emit::LlvmIr | Emit::Obj))
    };
    let mlir = timed(timings.as_deref_mut().map(|t| &mut t.frontend), || {
        if needed(Emit::Tokens) || needed(Emit::Ast) {
            let views = tsllvm_frontend::inspect(
                input,
                &source,
                opts.script,
                needed(Emit::Tokens),
                needed(Emit::Ast),
            )
            .map_err(|errors| frontend_error(input, errors))?;
            for (kind, data) in [(Emit::Tokens, views.tokens), (Emit::Ast, views.ast)] {
                if let Some(data) = data {
                    write(&artifact(kind), &data)?;
                }
            }
        }
        if last < Emit::Dyn {
            return Ok(String::new());
        }
        if opts.codegen.verbose {
            eprintln!("tsllvm: compile {} to dyn MLIR", input.display());
        }
        if is_library {
            let (mlir, header) =
                tsllvm_frontend::compile_library(input, &source, &opts.link.ffi_paths)
                    .map_err(|errors| frontend_error(input, errors))?;
            if destinations.iter().any(|(kind, _)| *kind == Emit::Header) {
                write(&artifact(Emit::Header), &header)?;
            }
            return Ok(mlir);
        }
        if opts.script {
            tsllvm_frontend::compile_script_to_mlir(input, &source, opts.test262_host)
        } else {
            tsllvm_frontend::compile(input, &source, &opts.link.ffi_paths, opts.test262_host)
        }
        .map_err(|errors| frontend_error(input, errors))
    })?;
    if last >= Emit::Obj {
        regexp::validate(&mlir, opts)?;
    }
    if needed(Emit::Dyn) {
        write(&artifact(Emit::Dyn), &mlir)?;
    }

    let mut requirements = None;
    if last >= Emit::MlirLlvm {
        let lowered_mlir = needed(Emit::MlirLlvm).then(|| artifact(Emit::MlirLlvm));
        let llvm_ir = needed(Emit::LlvmIr).then(|| artifact(Emit::LlvmIr));
        let bitcode = needed(Emit::LlvmBc).then(|| artifact(Emit::LlvmBc));
        let assembly = needed(Emit::Asm).then(|| artifact(Emit::Asm));
        // An MLIR-only build still requests a lowered artifact.
        let object = (last >= Emit::Obj).then(|| artifact(Emit::Obj));
        let runtime = if last >= Emit::LlvmIr {
            timed(
                timings.as_deref_mut().map(|t| &mut t.runtime_prepare),
                || runtime::bitcode(opts),
            )
            .map_err(|e| BuildError::failed("TSL2002", "runtime bitcode", e))?
        } else {
            Default::default()
        };
        let host_runtime = runtime_object.is_none()
            && opts.sysroot.is_none()
            && opts.target.as_deref().unwrap_or(RUNTIME_TARGET) == RUNTIME_TARGET;
        let providers = tsllvm_backend::RuntimeBitcode {
            core: &runtime,
            simdutf: if host_runtime {
                tsllvm_backend::SIMDUTF_BITCODE
            } else {
                &[]
            },
            fast_float: if host_runtime {
                tsllvm_backend::FAST_FLOAT_BITCODE
            } else {
                &[]
            },
        };
        let mut codegen = opts.codegen.clone();
        codegen.target = Some(opts.target.as_deref().unwrap_or(RUNTIME_TARGET).into());
        // A linker-only sysroot override selects the target C toolchain.
        // Other native link arguments can introduce application code.
        codegen.flush_native_stdio |= opts
            .link
            .inputs
            .iter()
            .any(|arg| !arg.starts_with("--sysroot="));
        codegen.separate_runtime = runtime_object.is_some();
        codegen.library = is_library;
        codegen.sections |= codegen.separate_runtime;
        requirements = Some(
            tsllvm_backend::compile_timed_with_providers(
                &mlir,
                providers,
                &codegen,
                Outputs {
                    lowered_mlir: lowered_mlir.as_deref(),
                    llvm_ir: llvm_ir.as_deref(),
                    bitcode: bitcode.as_deref(),
                    assembly: assembly.as_deref(),
                    object: object.as_deref(),
                },
                timings.as_deref_mut().map(|t| &mut t.backend),
            )
            .map_err(|e| BuildError::failed("TSL2003", "native code generation", e))?,
        );
    }
    let requirements = requirements.unwrap_or_default();
    if last == Emit::Staticlib {
        if let Some((_, construct)) = intl::required_services(&requirements) {
            return Err(BuildError::failed(
                "TSL2004",
                "archive",
                format!(
                    "{construct} requires provider linking, which is unavailable for static libraries"
                ),
            ));
        }
        timed(timings.map(|t| &mut t.system_link), || {
            let regex = if requirements.regexp_compiler {
                Some(regexp::archive(opts, scratch.path())?.ok_or(
                    "runtime RegExp requires libtsllvm_regexp.a for the target; set TSLLVM_REGEXP_ARCHIVE",
                )?)
            } else {
                None
            };
            library::archive(opts, &artifact(Emit::Obj), &artifact(last), regex.as_deref())
        })
        .map_err(|e| BuildError::failed("TSL2004", "archive", e))?;
    } else if matches!(last, Emit::Exe | Emit::Dylib) {
        let library_name = if last == Emit::Dylib {
            destinations
                .iter()
                .find(|(kind, _)| *kind == last)
                .and_then(|(_, dest)| dest.file_name())
        } else {
            None
        };
        timed(timings.map(|t| &mut t.system_link), || {
            let runtime = runtime_object
                .filter(|_| requirements.precompiled_runtime)
                .map(|bytes| {
                    let path = scratch.path().join("runtime.o");
                    std::fs::write(&path, bytes).map(|()| path)
                })
                .transpose()
                .map_err(|e| e.to_string())?;
            let normalization = (runtime.is_some() && requirements.normalization)
                .then(tsllvm_backend::normalization_object)
                .flatten()
                .map(|bytes| {
                    let path = scratch.path().join("normalize.o");
                    std::fs::write(&path, bytes).map(|()| path)
                })
                .transpose()
                .map_err(|e| e.to_string())?;
            link(
                opts,
                &artifact(Emit::Obj),
                [runtime.as_deref(), normalization.as_deref()],
                &artifact(last),
                requirements,
                library_name,
            )
        })
        .map_err(|e| BuildError::failed("TSL2004", "link", e))?;
    }
    for (kind, dest) in destinations {
        let artifact = artifact(kind);
        copy(&artifact, &dest)?;
        if opts.print_size {
            let bytes = std::fs::metadata(&artifact)
                .map_err(|e| format!("{}: {e}", artifact.display()))?
                .len();
            eprintln!("tsllvm-size: {bytes} bytes {}", dest.display());
        }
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
            "{stage} failed ({}): {cmd:?}\n{}{}",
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

fn link(
    opts: &BuildOptions,
    obj: &Path,
    runtime_objects: [Option<&Path>; 2],
    output: &Path,
    requirements: NativeRequirements,
    library_name: Option<&OsStr>,
) -> Result<(), String> {
    let link = &opts.link;
    let linker = link
        .linker
        .as_ref()
        .map(|path| path.as_os_str().to_owned())
        .or_else(|| std::env::var_os("TSLLVM_CC"));
    if linker.is_none() && opts.target.as_deref().is_some_and(|t| t != RUNTIME_TARGET) {
        return Err("linking an explicit foreign target requires --linker or TSLLVM_CC".into());
    }
    let linker = linker.unwrap_or_else(|| "cc".into());
    let mut cmd = Command::new(&linker);
    if let Some(target) = &opts.target {
        let name = Path::new(&linker).file_name().and_then(OsStr::to_str);
        if name.is_some_and(|name| name == "clang" || name.starts_with("clang-")) {
            cmd.arg(format!("--target={target}"));
        }
    }
    let macho = library::is_macho(opts);
    if macho
        && std::env::var_os("MACOSX_DEPLOYMENT_TARGET").is_none()
        && let Some(version) =
            library::macos_deployment_version(opts.target.as_deref().unwrap_or(RUNTIME_TARGET))
    {
        cmd.arg(format!("-mmacosx-version-min={version}"));
    }
    if let Some(root) = &opts.sysroot {
        cmd.arg(if macho { "-isysroot" } else { "--sysroot" })
            .arg(root);
    }
    if let Some(name) = library_name {
        if macho {
            let mut install_name = OsString::from("@rpath/");
            install_name.push(name);
            cmd.args(["-dynamiclib", "-Xlinker", "-install_name", "-Xlinker"])
                .arg(install_name);
        } else {
            cmd.args(["-shared", "-Xlinker", "-soname", "-Xlinker"])
                .arg(name);
        }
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
    if opts.codegen.sections || runtime_objects.iter().any(Option::is_some) {
        cmd.arg(if macho {
            "-Wl,-dead_strip"
        } else {
            "-Wl,--gc-sections"
        });
    }
    if link.strip {
        cmd.arg(if macho { "-Wl,-S,-x" } else { "-s" });
    } else if matches!(opts.codegen.debug_info, DebugInfo::None) {
        cmd.arg(if macho { "-Wl,-S" } else { "-Wl,--strip-debug" });
    }
    cmd.arg(obj)
        .args(runtime_objects.into_iter().flatten())
        .args(&link.inputs);
    if requirements.regexp_compiler {
        regexp::link(
            &mut cmd,
            opts,
            output.parent().expect("link output directory"),
        )?;
    }
    intl::link(&mut cmd, opts, requirements)?;
    cmd.arg("-lm").arg("-o").arg(output);
    run_tool("link", &mut cmd, opts.codegen.verbose).map_err(regexp::explain_link_error)
}
