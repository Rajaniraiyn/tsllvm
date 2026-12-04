//! Build stages and the native linker driver.

mod backend;
mod error;
mod frontend;
mod intl;
mod library;
mod link;
mod regexp;
mod runtime;

pub use error::{BuildError, BuildStage};
use std::ffi::{OsStr, OsString};
use std::io;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::sync::atomic::{AtomicUsize, Ordering};
pub use tsllvm_backend::ValueEncoding;
use tsllvm_backend::{CompileOptions, Outputs};

/// A private directory removed when the build or run finishes.
pub struct Scratch {
    dir: PathBuf,
    keep: bool,
}

impl Scratch {
    pub fn new() -> Result<Self, BuildError> {
        Self::in_dir(&std::env::temp_dir(), false).map_err(|error| BuildStage::Io.error(error))
    }

    pub fn path(&self) -> &Path {
        &self.dir
    }

    fn in_dir(root: &Path, keep: bool) -> io::Result<Self> {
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
                Err(e) => return Err(io::Error::new(e.kind(), format!("{}: {e}", dir.display()))),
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

#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, usage_rs::ValueEnum)]
pub enum Emit {
    Tokens,
    Ast,
    Dyn,
    #[usage(name = "h")]
    Header,
    MlirLlvm,
    LlvmIr,
    #[usage(name = "bc", alias = "llvm-bc")]
    LlvmBc,
    Asm,
    #[usage(alias = "object")]
    Obj,
    Exe,
    Staticlib,
    #[usage(alias = "cdylib")]
    Dylib,
}

impl Emit {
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

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, usage_rs::ValueEnum)]
pub enum Kind {
    #[default]
    Exe,
    #[usage(name = "object", alias = "obj")]
    Obj,
    Staticlib,
    #[usage(alias = "cdylib")]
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

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, usage_rs::ValueEnum)]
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

fn write(path: &Path, data: &str) -> Result<(), BuildError> {
    std::fs::write(path, data).map_err(|e| BuildStage::Io.path_error(path, e))
}

fn copy(from: &Path, to: &Path) -> Result<(), BuildError> {
    if to == Path::new("-") {
        let mut src = std::fs::File::open(from).map_err(|e| BuildStage::Io.path_error(from, e))?;
        io::copy(&mut src, &mut io::stdout().lock())
            .map_err(|e| BuildStage::Io.error(format_args!("stdout: {e}")))?;
    } else {
        let parent = to.parent().filter(|path| !path.as_os_str().is_empty());
        let stage = Scratch::in_dir(parent.unwrap_or(Path::new(".")), false)
            .map_err(|error| BuildStage::Io.error(error))?;
        let staged = stage.path().join("artifact");
        std::fs::copy(from, &staged).map_err(|e| BuildStage::Io.path_error(to, e))?;
        std::fs::rename(&staged, to).map_err(|e| BuildStage::Io.path_error(to, e))?;
    }
    Ok(())
}

fn output_path(path: &Path) -> io::Result<PathBuf> {
    std::fs::canonicalize(path).or_else(|_| std::path::absolute(path))
}

#[derive(Default)]
pub struct BuildTimings {
    pub frontend: u64,
    pub runtime_prepare: u64,
    pub backend: tsllvm_backend::PhaseTimings,
    pub system_link: u64,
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
    // A script cannot import node:ffi statically, so no open could be linked.
    if opts.script && !opts.link.ffi_paths.is_empty() {
        return Err(BuildStage::Usage.error("--ffi-link requires a module input, not --script"));
    }
    if opts.link.archiver.is_some() && opts.kind != Kind::Staticlib {
        return Err(BuildStage::Usage.error("--archiver requires --kind=staticlib"));
    }
    if emit.iter().any(|kind| match kind {
        Emit::Header => !is_library,
        Emit::Exe => is_library,
        Emit::Staticlib | Emit::Dylib => *kind != primary,
        _ => false,
    }) {
        return Err(BuildStage::Usage.error("requested --emit is incompatible with --kind"));
    }
    let runtime_object = runtime::separate(opts, emit);
    if opts.runtime_link == RuntimeLink::Precompiled && runtime_object.is_none() {
        return Err(BuildStage::Usage.error(
            "--runtime-link=precompiled requires an ordinary Linux host executable build at -O0 or -O2",
        ));
    }
    let last = *emit.iter().max().expect("at least one artifact");
    let macho = library::is_macho(opts);
    if emit.contains(&Emit::Exe) && macho && opts.link.static_link {
        return Err(BuildStage::Usage
            .error("macOS executable linking requires libSystem; --static is unavailable"));
    }
    let stem = input
        .file_stem()
        .ok_or_else(|| BuildStage::Usage.error("the input has no filename"))?;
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
        return Err(BuildStage::Usage.error("-o - requires a single non-linked artifact"));
    }
    if is_library && emit.contains(&primary) && !emit.contains(&Emit::Header) {
        let library_path = &destinations
            .iter()
            .find(|(kind, _)| *kind == primary)
            .unwrap()
            .1;
        let header = library_path.with_extension("h");
        if header == *library_path {
            return Err(BuildStage::Usage.error("library and header output paths would collide"));
        }
        destinations.push((Emit::Header, header));
    }

    let source_path =
        std::fs::canonicalize(input).map_err(|e| BuildStage::Io.path_error(input, e))?;
    for (_, dest) in &destinations {
        if dest != Path::new("-") && output_path(dest).is_ok_and(|path| path == source_path) {
            return Err(BuildStage::Usage.error(format!(
                "output would overwrite the input: {}",
                dest.display()
            )));
        }
    }
    let source = std::fs::read_to_string(input).map_err(|e| BuildStage::Io.path_error(input, e))?;
    let scratch = if let Some(root) = &opts.keep_temps {
        std::fs::create_dir_all(root).map_err(|e| BuildStage::Io.path_error(root, e))?;
        let scratch = Scratch::in_dir(root, true).map_err(|error| BuildStage::Io.error(error))?;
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
    let frontend_outputs = frontend::Outputs {
        tokens: needed(Emit::Tokens).then(|| artifact(Emit::Tokens)),
        ast: needed(Emit::Ast).then(|| artifact(Emit::Ast)),
        header: destinations
            .iter()
            .any(|(kind, _)| *kind == Emit::Header)
            .then(|| artifact(Emit::Header)),
    };
    let mlir = timed(timings.as_deref_mut().map(|t| &mut t.frontend), || {
        frontend::compile(input, &source, opts, last >= Emit::Dyn, frontend_outputs)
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
            )?
        } else {
            Default::default()
        };
        requirements = Some(backend::compile(
            &mlir,
            &runtime,
            opts,
            runtime_object.is_some(),
            Outputs {
                lowered_mlir: lowered_mlir.as_deref(),
                llvm_ir: llvm_ir.as_deref(),
                bitcode: bitcode.as_deref(),
                assembly: assembly.as_deref(),
                object: object.as_deref(),
            },
            timings.as_deref_mut().map(|t| &mut t.backend),
        )?);
    }
    let requirements = requirements.unwrap_or_default();
    if last == Emit::Staticlib {
        link::validate_archive(&requirements)?;
        timed(timings.map(|t| &mut t.system_link), || {
            link::archive(
                opts,
                &artifact(Emit::Obj),
                &artifact(last),
                scratch.path(),
                requirements,
            )
        })?;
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
            link::executable(
                opts,
                &artifact(Emit::Obj),
                &artifact(last),
                scratch.path(),
                runtime_object,
                requirements,
                library_name,
            )
        })?;
    }
    for (kind, dest) in destinations {
        let artifact = artifact(kind);
        copy(&artifact, &dest)?;
        if opts.print_size {
            let bytes = std::fs::metadata(&artifact)
                .map_err(|e| BuildStage::Io.path_error(&artifact, e))?
                .len();
            eprintln!("tsllvm-size: {bytes} bytes {}", dest.display());
        }
    }
    Ok(())
}

fn run_tool(
    stage: BuildStage,
    tool: &str,
    cmd: &mut Command,
    verbose: bool,
) -> Result<(), BuildError> {
    if verbose {
        eprintln!("tsllvm: {tool}: {cmd:?}");
    }
    let out = cmd
        .output()
        .map_err(|e| stage.error(format_args!("{tool}: {:?}: {e}", cmd.get_program())))?;
    if !out.status.success() {
        return Err(stage.error(format_args!(
            "{tool} failed ({}): {cmd:?}\n{}{}",
            out.status,
            String::from_utf8_lossy(&out.stdout),
            String::from_utf8_lossy(&out.stderr)
        )));
    }
    if !out.stderr.is_empty() {
        eprint!("{}", String::from_utf8_lossy(&out.stderr));
    }
    Ok(())
}
