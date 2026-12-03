//! Command-line syntax: one derive struct per subcommand.
//!
//! Options that an open issue plans are declared here too, typed and hidden from help. Using
//! one fails with [`Parked`] from [`Command::parked`], the one place that refuses them.

use std::ffi::{OsStr, OsString};
use std::fmt;
use std::path::PathBuf;
use std::str::FromStr;
use tsllvm::driver::{BuildOptions, Emit, Kind, RuntimeLink, ValueEncoding};
use tsllvm_backend::{DebugInfo, OptLevel};
use usage_rs::spec::{ArgGroup, ArgumentState, FlagMeta};
use usage_rs::{Args, Cli, Event, Flag, Subcommands, ValueEnum};

const EXIT_STATUS: &str = "Exit status 1 indicates a compile failure. Status 2 indicates a usage \
or I/O error.\nThe run command exits with the program's status (128 + signal on Unix).";

/// The `-C` keys, appended to `build` and `run` help as a table usage-rs would reflow.
const CODEGEN_HELP: &str = "
Code generation options (-C key=value):
  debuginfo=0|1|2                 Emit no debug info, line tables, or full debug scopes
  intl-locales=all|<locales>      Select a prepared Intl locale profile
  target-cpu=<cpu>                Target CPU
  target-feature=<features>       Comma-separated LLVM target features, such as +avx2
  relocation-model=pic|static     LLVM relocation model
  code-model=<model>              LLVM code model
  value-encoding=nanbox|jsc       Boxed value layout (default nanbox)
  keep-builtins=reachable|all     Runtime reachability profile (default reachable)
  stable-own-data=on|off          Reuse proven stable data snapshots (default on)
  llvm-facts=off|check           Check decoded String ABI facts at runtime (default off)
  hot-cold-splitting=on|off       Outline cold LLVM regions in optimized builds (default off)";

/// Compile JavaScript and TypeScript to native code
#[derive(Cli)]
#[usage(
    bin = "tsllvm",
    unknown_flags = "error",
    disable_help_subcommand,
    after_help = EXIT_STATUS
)]
pub struct Tsllvm {
    #[usage(subcommand)]
    pub command: Command,
}

#[derive(Subcommands)]
pub enum Command {
    /// Compile JavaScript or TypeScript to native artifacts
    Build(Box<Build>),
    /// Build and run a program, forwarding arguments after the input
    Run(Box<Run>),
    /// Check module resolution and front-end compilation
    Check(Frontend),
    /// Check syntax and early errors; --batch reads JSON lines
    Parse(Parse),
    /// Print dyn-dialect MLIR
    EmitMlir(Frontend),
    /// Print shell completions
    Completions(Completions),
}

// Every long switch declares `bool_value`, so an attached word other than `true` or `false`
// is refused rather than dropped.

/// Compile JavaScript or TypeScript to native artifacts
#[derive(Args)]
pub struct Build {
    /// Output path or base path; - writes one non-linked artifact to stdout
    #[usage(short = 'o', value_name = "PATH")]
    pub output: Option<PathBuf>,
    /// Default artifact when --emit is omitted (default exe)
    #[usage(long, value_enum)]
    pub kind: Option<Kind>,
    /// Comma-separated stages to write
    #[usage(long, value_enum, delimiter = ',', value_name = "KINDS")]
    pub emit: Vec<Emit>,
    /// Archiver for static libraries (default ar or TSLLVM_AR)
    #[usage(long, value_name = "PATH")]
    pub archiver: Option<PathBuf>,
    #[usage(flatten)]
    pub native: Native,
    /// Input file
    #[usage(value_name = "FILE")]
    pub input: PathBuf,
}

/// Build and run a program, forwarding arguments after the input
#[derive(Args)]
pub struct Run {
    #[usage(flatten)]
    pub native: Native,
    /// Input file; later arguments go to the program
    #[usage(value_name = "FILE", double_dash = "automatic")]
    pub input: PathBuf,
    /// Arguments for the program
    #[usage(double_dash = "preserve")]
    pub args: Vec<OsString>,
}

/// Options shared by `build` and `run`.
#[derive(Args)]
pub struct Native {
    /// Optimization level (default 2)
    #[usage(short = 'O', value_enum, value_name = "LEVEL")]
    pub optimization: Option<Level>,
    /// Runtime link mode (default auto)
    #[usage(
        long = "runtime-link",
        value_enum,
        env = "TSLLVM_RUNTIME_LINK",
        value_name = "MODE"
    )]
    pub runtime_link: Option<RuntimeLink>,
    /// Compile an ECMAScript script outside the Node module wrapper
    #[usage(long, bool_value)]
    pub script: bool,
    /// Install the Test262 host object before evaluation
    #[usage(long = "test262-host", bool_value)]
    pub test262_host: bool,
    /// Prototype static image for pure ESM string initializers
    #[usage(long = "module-image", bool_value)]
    pub module_image: bool,
    /// LLVM target triple
    #[usage(long, value_name = "TRIPLE")]
    pub target: Option<String>,
    /// Target headers and libraries
    #[usage(long, value_name = "PATH")]
    pub sysroot: Option<PathBuf>,
    /// `-g` and `-C`, in command-line order.
    #[usage(arg_group)]
    pub codegen: Vec<Codegen>,
    /// Replace the MLIR pass pipeline
    #[usage(long, value_name = "PIPELINE")]
    pub pipeline: Option<String>,
    /// Pass one option to MLIR (-Xmlir) or LLVM (-Xllvm)
    #[usage(
        long = "Xmlir",
        visible_alias = "Xllvm",
        value_name = "OPT",
        allow_hyphen_values
    )]
    pub downstream: Vec<String>,
    /// Linker compiler driver (default cc or TSLLVM_CC)
    #[usage(long, value_name = "PATH")]
    pub linker: Option<PathBuf>,
    /// `-L`, `-l`, `--link-arg` and `-Xlinker`, in command-line order.
    #[usage(arg_group)]
    pub link_inputs: Vec<LinkInput>,
    /// Bind literal node:ffi opens through the native linker
    #[usage(long = "ffi-link", value_name = "PATH")]
    pub ffi_link: Vec<String>,
    /// Link a static executable
    #[usage(long = "static", overrides = "--dynamic", bool_value)]
    pub static_link: bool,
    /// Use dynamic linking for an executable (default)
    #[usage(long, overrides = "--static", bool_value)]
    pub dynamic: bool,
    /// Link a position-independent executable
    #[usage(long, overrides = "--no-pie", bool_value)]
    pub pie: bool,
    /// Disable position-independent executable linking
    #[usage(long = "no-pie", overrides = "--pie", bool_value)]
    pub no_pie: bool,
    /// Split function/data sections and prune unused sections
    #[usage(long = "gc-sections", bool_value)]
    pub gc_sections: bool,
    /// Strip symbols from the executable
    #[usage(long, bool_value)]
    pub strip: bool,
    /// Save intermediates in a private subdirectory
    #[usage(long = "keep-temps", value_name = "DIR")]
    pub keep_temps: Option<PathBuf>,
    /// Print one JSON phase timing record in nanoseconds on stderr
    #[usage(long = "time-phases", bool_value)]
    pub time_phases: bool,
    /// Report MLIR and LLVM pass timings
    #[usage(long = "time-passes", bool_value)]
    pub time_passes: bool,
    /// Print a report to stderr
    #[usage(long, value_enum, value_name = "REPORT")]
    pub print: Vec<Report>,
    /// Print build stages and tool invocations
    #[usage(short = 'v')]
    pub verbose: bool,
    /// Whole-program optimization across JS modules, the runtime and native bitcode
    #[usage(long, value_enum, hide)]
    pub lto: Option<Lto>,
}

/// One input file, for `check` and `emit-mlir`
#[derive(Args)]
pub struct Frontend {
    /// Input file
    #[usage(value_name = "FILE")]
    pub input: PathBuf,
}

/// Check syntax and early errors; --batch reads JSON lines
#[derive(Args)]
pub struct Parse {
    /// Parse as an ECMAScript module
    #[usage(long, bool_value)]
    pub module: bool,
    /// Parse in strict mode
    #[usage(long, bool_value)]
    pub strict: bool,
    /// Read JSON lines with path, module and strict fields
    #[usage(long, bool_value, conflicts("--module", "--strict", "files"))]
    pub batch: bool,
    /// Input files
    #[usage(value_name = "FILE", required_unless = "--batch")]
    pub files: Option<Vec<PathBuf>>,
}

/// Print shell completions
#[derive(Args)]
pub struct Completions {
    #[usage(value_enum)]
    pub shell: Shell,
}

#[derive(Clone, Copy, PartialEq, Eq, ValueEnum)]
pub enum Report {
    Passes,
    Size,
}

#[derive(Clone, Copy, ValueEnum)]
pub enum Shell {
    Bash,
    Fish,
    Zsh,
}

#[derive(Clone, Copy, ValueEnum)]
pub enum Lto {
    Off,
    Thin,
    Full,
}

/// An `-O` level.
#[derive(Clone, Copy, ValueEnum)]
pub enum Level {
    #[usage(name = "0")]
    O0,
    #[usage(name = "1")]
    O1,
    #[usage(name = "2")]
    O2,
    #[usage(name = "3")]
    O3,
    #[usage(name = "s")]
    Os,
    #[usage(name = "z")]
    Oz,
}

impl From<Level> for OptLevel {
    fn from(level: Level) -> Self {
        match level {
            Level::O0 => Self::O0,
            Level::O1 => Self::O1,
            Level::O2 => Self::O2,
            Level::O3 => Self::O3,
            Level::Os => Self::Os,
            Level::Oz => Self::Oz,
        }
    }
}

/// A `-C debuginfo` level.
#[derive(Clone, Copy, ValueEnum)]
pub enum DebugLevel {
    #[usage(name = "0")]
    None,
    #[usage(name = "1")]
    LineTables,
    #[usage(name = "2")]
    Full,
}

impl From<DebugLevel> for DebugInfo {
    fn from(level: DebugLevel) -> Self {
        match level {
            DebugLevel::None => Self::None,
            DebugLevel::LineTables => Self::LineTables,
            DebugLevel::Full => Self::Full,
        }
    }
}

/// `-C intl-locales`: `all`, or comma-separated language tags.
pub struct IntlLocales(String);

impl FromStr for IntlLocales {
    type Err = String;

    fn from_str(locales: &str) -> Result<Self, String> {
        let tag = |tag: &str| {
            tag.as_bytes().first().is_some_and(u8::is_ascii_alphabetic)
                && tag.bytes().all(|c| c.is_ascii_alphanumeric() || c == b'-')
        };
        if locales != "all" && !locales.split(',').all(tag) {
            return Err("-C intl-locales expects all or comma-separated language tags".into());
        }
        Ok(Self(locales.to_owned()))
    }
}

#[derive(Clone, Copy, PartialEq, Eq, ValueEnum)]
pub enum Switch {
    On,
    Off,
}

#[derive(Clone, Copy, PartialEq, Eq, ValueEnum)]
pub enum Builtins {
    Reachable,
    All,
}

/// One `-C key=value` option, or `-g`, which is `-C debuginfo=2`.
pub enum Codegen {
    DebugInfo(DebugLevel),
    IntlLocales(IntlLocales),
    TargetCpu(String),
    TargetFeature(String),
    RelocationModel(String),
    CodeModel(String),
    ValueEncoding(ValueEncoding),
    KeepBuiltins(Builtins),
    StableOwnData(Switch),
    LlvmFacts(Facts),
    HotColdSplitting(Switch),
    Planned(Planned),
}

/// `-C` keys that open issues plan. The values are typed now and read when each lands.
#[expect(
    dead_code,
    reason = "Command::parked refuses these before a build reads them"
)]
pub enum Planned {
    /// Trap when a static memory fact does not hold.
    MemFacts(Facts),
    /// Heap management strategy.
    Memory(Memory),
    /// Systems-profile allocation policy.
    Alloc(Alloc),
    /// Systems-profile uncaught-exception policy.
    Throw(Throw),
}

#[derive(ValueEnum)]
pub enum Facts {
    Off,
    Check,
}

#[derive(ValueEnum)]
pub enum Memory {
    Trace,
    Static,
}

#[derive(ValueEnum)]
pub enum Alloc {
    Hosted,
    Arena,
    Regions,
    None,
}

#[derive(ValueEnum)]
pub enum Throw {
    Unwind,
    Abort,
}

/// The `-C key` value `value`, or the words that key accepts.
fn choice<T: usage_rs::spec::ValueEnum>(key: &str, value: &str) -> Result<T, String> {
    T::from_choice(value).ok_or_else(|| format!("-C {key} expects {}", T::CHOICES.join(" or ")))
}

impl FromStr for Codegen {
    type Err = String;

    fn from_str(option: &str) -> Result<Self, String> {
        let (key, value) = option
            .split_once('=')
            .filter(|(_, value)| !value.is_empty())
            .ok_or("-C requires key=value")?;
        Ok(match key {
            "debuginfo" => Self::DebugInfo(choice(key, value)?),
            "intl-locales" => Self::IntlLocales(value.parse()?),
            "target-cpu" => Self::TargetCpu(value.into()),
            "target-feature" => Self::TargetFeature(value.into()),
            "relocation-model" => Self::RelocationModel(value.into()),
            "code-model" => Self::CodeModel(value.into()),
            "value-encoding" => Self::ValueEncoding(value.parse()?),
            "keep-builtins" => Self::KeepBuiltins(choice(key, value)?),
            "stable-own-data" => Self::StableOwnData(choice(key, value)?),
            "hot-cold-splitting" => Self::HotColdSplitting(choice(key, value)?),
            "llvm-facts" => Self::LlvmFacts(choice(key, value)?),
            "mem-facts" => Self::Planned(Planned::MemFacts(choice(key, value)?)),
            "memory" => Self::Planned(Planned::Memory(choice(key, value)?)),
            "alloc" => Self::Planned(Planned::Alloc(choice(key, value)?)),
            "throw" => Self::Planned(Planned::Throw(choice(key, value)?)),
            _ => return Err(format!("unknown -C option: {key}")),
        })
    }
}

/// A native library, `NAME`, `static=NAME` or `dylib=NAME`, as linker driver arguments.
pub struct Library(Vec<String>);

impl FromStr for Library {
    type Err = String;

    fn from_str(option: &str) -> Result<Self, String> {
        let (kind, name) = option.split_once('=').unwrap_or(("", option));
        let valid = |c: u8| c.is_ascii_alphanumeric() || b"._+-".contains(&c);
        if name.is_empty() || !name.bytes().all(valid) {
            return Err(format!("invalid library name: {name}"));
        }
        Ok(Self(match kind {
            "" => vec![format!("-l{name}")],
            "static" => vec![format!("-l:lib{name}.a")],
            "dylib" => vec![
                "-Wl,--push-state,-Bdynamic".into(),
                format!("-l:lib{name}.so"),
                "-Wl,--pop-state".into(),
            ],
            _ => return Err(format!("unknown library kind: {kind}")),
        }))
    }
}

/// One linker input. `-L`, `-l`, `--link-arg` and `-Xlinker` share one list, because the
/// linker reads search paths, libraries and objects in order.
pub enum LinkInput {
    Search(String),
    Library(Library),
    LinkArg(String),
    Xlinker(String),
}

impl LinkInput {
    /// The linker compiler driver arguments this input becomes.
    fn arguments(&self) -> Vec<String> {
        match self {
            Self::Search(dir) => vec![format!("-L{dir}")],
            Self::Library(library) => library.0.clone(),
            Self::LinkArg(arg) => vec![arg.clone()],
            Self::Xlinker(arg) => vec!["-Xlinker".into(), arg.clone()],
        }
    }
}

/// A group of flags held by one `Vec` field in command-line order, each occurrence typed by
/// [`Ordered::member`].
///
/// This is what `#[derive(ArgGroup)] #[usage(multiple)]` generates, written by hand because a
/// derived member always has a long form and never takes a value that starts with `-`, and
/// `-L`, `-g` and `-Xlinker -rpath` need both. [`ordered_group!`] implements [`ArgGroup`] from it.
trait Ordered: Sized {
    const NAME: &'static str;
    /// Statics, because the parser hands back the flag it matched by reference.
    const FLAGS: &'static [&'static Flag<'static>];
    const FLAG_METAS: &'static [FlagMeta<'static>];
    /// Selectors for [`Self::FLAGS`], in the same order.
    const MEMBERS: &'static [&'static str];

    /// One occurrence of `FLAGS[index]`, with its word if it takes one.
    fn member(index: usize, word: Option<&str>) -> Result<Self, String>;
}

/// Each occurrence of an [`Ordered`] group's flags: the flag's index and its word.
#[derive(Default)]
pub struct Occurrences(Vec<(usize, Option<Vec<u8>>)>);

/// A value-taking member of an ordered group, at `index` in the group keyed by `group`.
const fn member_flag(
    group: u32,
    index: u64,
    name: &'static str,
    shorts: &'static [u8],
    longs: &'static [&'static str],
    allow_hyphen_values: bool,
) -> Flag<'static> {
    Flag {
        key: usage_rs::key_base(module_path!(), group) | index,
        name,
        longs,
        shorts,
        allow_hyphen_values,
        ..Flag::VALUE
    }
}

/// Help for one member of an ordered group.
const fn member_meta(
    flag: &'static Flag<'static>,
    value_name: Option<&'static str>,
    help: &'static str,
) -> FlagMeta<'static> {
    FlagMeta {
        flag,
        help: Some(help),
        value_name,
        repeatable: true,
        ..FlagMeta::EMPTY
    }
}

macro_rules! ordered_group {
    ($($group:ty),*) => {$(
        impl ArgGroup for $group {
            const NAME: &'static str = <Self as Ordered>::NAME;
            const FLAGS: &'static [&'static Flag<'static>] = <Self as Ordered>::FLAGS;
            const FLAG_METAS: &'static [FlagMeta<'static>] = <Self as Ordered>::FLAG_METAS;
            const MEMBERS: &'static [&'static str] = <Self as Ordered>::MEMBERS;
            const MULTIPLE: bool = true;
            type Partial = Occurrences;

            fn apply(partial: &mut Occurrences, event: &Event<'_, '_, '_>) -> bool {
                let Event::Flag { flag, value, .. } = event else {
                    return false;
                };
                let found = <Self as Ordered>::FLAGS
                    .iter()
                    .position(|member| std::ptr::eq(*member, *flag));
                found.map(|index| partial.0.push((index, value.map(<[u8]>::to_vec))))
                    .is_some()
            }

            fn any_given(partial: &Occurrences) -> Option<&'static str> {
                let (index, _) = partial.0.first()?;
                Some(<Self as Ordered>::FLAGS[*index].name)
            }

            fn conflict(_: &Occurrences) -> Option<(&'static str, &'static str)> {
                None
            }

            /// Unused: a multiple group is read through `try_build_many`.
            fn build(_: &Occurrences) -> Option<Self> {
                None
            }

            fn try_build_many(
                partial: &Occurrences,
            ) -> Result<Vec<Self>, usage_rs::Error<'static, 'static>> {
                let each = partial.0.iter().map(|(index, word)| {
                    let name = <Self as Ordered>::FLAGS[*index].name;
                    let word = word.clone().map(String::from_utf8).transpose();
                    let word = word.map_err(|bad| usage_rs::invalid_utf8_value(name, bad))?;
                    Self::member(*index, word.as_deref()).map_err(|reason| {
                        usage_rs::invalid_parsed_value(name, word.unwrap_or_default(), &reason)
                    })
                });
                each.collect()
            }

            fn argument_state(partial: &Occurrences, selector: &str) -> Option<ArgumentState> {
                let index = <Self as Ordered>::MEMBERS.iter().position(|member| *member == selector)?;
                let given = partial.0.iter().any(|(given, _)| *given == index);
                let name = <Self as Ordered>::FLAGS[index].name;
                Some(ArgumentState { name, given, satisfied: given })
            }

            fn argument_matches(_: &Occurrences, _: &str, _: &[u8]) -> Option<bool> {
                None
            }

            fn displace(_: &mut Occurrences, _: &str) -> bool {
                false
            }

            fn event_matches(event: &Event<'_, '_, '_>, selector: &str) -> bool {
                let Event::Flag { flag, .. } = event else {
                    return false;
                };
                let mut members = <Self as Ordered>::MEMBERS.iter().zip(<Self as Ordered>::FLAGS);
                members.any(|(member, known)| *member == selector && std::ptr::eq(*known, *flag))
            }
        }
    )*};
}

ordered_group!(Codegen, LinkInput);

static DEBUG: Flag = Flag {
    takes_value: false,
    ..member_flag(1, 0, "g", b"g", &[], false)
};
static CODEGEN: Flag = member_flag(1, 1, "C", b"C", &[], false);

impl Ordered for Codegen {
    const NAME: &'static str = "codegen";
    const FLAGS: &'static [&'static Flag<'static>] = &[&DEBUG, &CODEGEN];
    const FLAG_METAS: &'static [FlagMeta<'static>] = &[
        member_meta(&DEBUG, None, "Emit source debug information (debuginfo=2)"),
        member_meta(
            &CODEGEN,
            Some("KEY=VALUE"),
            "Set a code generation option listed below",
        ),
    ];
    const MEMBERS: &'static [&'static str] = &["-g", "-C"];

    fn member(index: usize, word: Option<&str>) -> Result<Self, String> {
        match word {
            Some(option) if index == 1 => option.parse(),
            _ => Ok(Self::DebugInfo(DebugLevel::Full)),
        }
    }
}

static SEARCH: Flag = member_flag(2, 0, "L", b"L", &[], false);
static LIBRARY: Flag = member_flag(2, 1, "l", b"l", &[], false);
static LINK_ARG: Flag = member_flag(2, 2, "link-arg", b"", &["link-arg"], true);
static XLINKER: Flag = member_flag(2, 3, "Xlinker", b"", &["Xlinker"], true);

impl Ordered for LinkInput {
    const NAME: &'static str = "link-input";
    const FLAGS: &'static [&'static Flag<'static>] = &[&SEARCH, &LIBRARY, &LINK_ARG, &XLINKER];
    const FLAG_METAS: &'static [FlagMeta<'static>] = &[
        member_meta(
            &SEARCH,
            Some("DIR"),
            "Add a native library search directory",
        ),
        member_meta(
            &LIBRARY,
            Some("LIB"),
            "Link a native library; use static= or dylib= to specify a kind",
        ),
        member_meta(
            &LINK_ARG,
            Some("ARG"),
            "Pass an argument to the linker compiler driver",
        ),
        member_meta(
            &XLINKER,
            Some("ARG"),
            "Pass an argument to the native linker",
        ),
    ];
    const MEMBERS: &'static [&'static str] = &["-L", "-l", "--link-arg", "--Xlinker"];

    fn member(index: usize, word: Option<&str>) -> Result<Self, String> {
        let word = word.unwrap_or_default();
        Ok(match index {
            0 => Self::Search(word.into()),
            1 => Self::Library(word.parse()?),
            2 => Self::LinkArg(word.into()),
            _ => Self::Xlinker(word.into()),
        })
    }
}

/// A declared option whose implementation an open issue tracks.
pub struct Parked {
    pub flag: &'static str,
    pub issue: u32,
}

impl fmt::Display for Parked {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let Self { flag, issue } = self;
        write!(
            f,
            "{flag} is planned but not implemented yet (tracked in #{issue})"
        )
    }
}

impl Command {
    /// The first planned option this invocation uses.
    pub fn parked(&self) -> Option<Parked> {
        let native = match self {
            Self::Build(build) => &build.native,
            Self::Run(run) => &run.native,
            _ => return None,
        };
        let (flag, issue) = native.lto.map(|_| ("--lto", 726)).or_else(|| {
            native.codegen.iter().find_map(|option| match option {
                Codegen::Planned(Planned::MemFacts(_)) => Some(("-C mem-facts", 717)),
                Codegen::Planned(Planned::Memory(_)) => Some(("-C memory", 717)),
                Codegen::Planned(Planned::Alloc(_)) => Some(("-C alloc", 754)),
                Codegen::Planned(Planned::Throw(_)) => Some(("-C throw", 754)),
                _ => None,
            })
        })?;
        Some(Parked { flag, issue })
    }
}

impl Native {
    /// Driver options for this command line.
    pub fn options(&self) -> BuildOptions {
        let mut opts = BuildOptions {
            runtime_link: self.runtime_link.unwrap_or_default(),
            script: self.script,
            test262_host: self.test262_host,
            module_image: self.module_image,
            print_size: self.print.contains(&Report::Size),
            keep_temps: self.keep_temps.clone(),
            target: self.target.clone(),
            sysroot: self.sysroot.clone(),
            ..Default::default()
        };
        let codegen = &mut opts.codegen;
        codegen.optimization = self.optimization.map_or_else(Default::default, Into::into);
        codegen.pipeline = self.pipeline.clone();
        codegen.arguments = self.downstream.clone();
        codegen.print_passes = self.print.contains(&Report::Passes);
        codegen.time_passes = self.time_passes;
        codegen.verbose = self.verbose;
        codegen.sections = self.gc_sections;
        for option in &self.codegen {
            match option {
                Codegen::DebugInfo(level) => codegen.debug_info = (*level).into(),
                Codegen::IntlLocales(locales) => opts.intl_locales = Some(locales.0.clone()),
                Codegen::TargetCpu(cpu) => codegen.target_cpu = Some(cpu.clone()),
                Codegen::TargetFeature(features) => {
                    let all = codegen.target_features.get_or_insert_with(String::new);
                    if !all.is_empty() {
                        all.push(',');
                    }
                    all.push_str(features);
                }
                Codegen::RelocationModel(model) => codegen.relocation_model = Some(model.clone()),
                Codegen::CodeModel(model) => codegen.code_model = Some(model.clone()),
                Codegen::ValueEncoding(encoding) => codegen.value_encoding = *encoding,
                Codegen::KeepBuiltins(set) => codegen.keep_builtins = *set == Builtins::All,
                Codegen::StableOwnData(on) => codegen.disable_stable_own_data = *on == Switch::Off,
                Codegen::LlvmFacts(mode) => codegen.check_llvm_facts = matches!(mode, Facts::Check),
                Codegen::HotColdSplitting(on) => codegen.hot_cold_splitting = *on == Switch::On,
                Codegen::Planned(_) => unreachable!("Command::parked refuses planned options"),
            }
        }
        let link = &mut opts.link;
        link.linker = self.linker.clone();
        link.ffi_paths = self.ffi_link.clone();
        link.static_link = self.static_link;
        link.pie = (self.pie || self.no_pie).then_some(self.pie);
        link.strip = self.strip;
        link.inputs = self
            .link_inputs
            .iter()
            .flat_map(LinkInput::arguments)
            .collect();
        opts
    }
}

impl Build {
    pub fn options(&self) -> BuildOptions {
        let mut opts = self.native.options();
        opts.kind = self.kind.unwrap_or_default();
        for kind in &self.emit {
            if !opts.emit.contains(kind) {
                opts.emit.push(*kind);
            }
        }
        opts.link.archiver = self.archiver.clone();
        opts
    }
}

/// Long flags spelled with one dash, as compiler drivers spell `-Xlinker`.
///
/// usage-argv reads every word that starts with a single `-` as a cluster of shorts, and
/// [`Flag::longs`] are matched only after `--`, so the parser declares `--Xlinker` and
/// [`normalize`] adds the second dash before parsing.
const SINGLE_DASH: &[&str] = &["Xmlir", "Xllvm", "Xlinker"];

/// Rewrite the [`SINGLE_DASH`] spellings to the double-dash form the parser declares. The
/// detached values of value-forwarding flags and every word after `--` stay as given.
pub fn normalize(argv: &[OsString]) -> Vec<OsString> {
    let (mut value, mut rest) = (false, false);
    argv.iter()
        .map(|word| {
            let text = word.to_str().unwrap_or_default();
            if std::mem::take(&mut value) || rest {
                return word.clone();
            }
            let name = text.strip_prefix('-').unwrap_or_default();
            let single = SINGLE_DASH.contains(&name.split('=').next().unwrap_or_default());
            let long = name.strip_prefix('-').unwrap_or_default();
            rest = text == "--";
            value =
                SINGLE_DASH.contains(&name) || SINGLE_DASH.contains(&long) || long == "link-arg";
            if single {
                format!("-{text}").into()
            } else {
                word.clone()
            }
        })
        .collect()
}

/// A help page, with single-dash flags spelled as they are typed.
pub fn help(cmd: &usage_rs::Command<'_>, long: bool, style: usage_rs::help::Style) -> String {
    let mut page = Tsllvm::render_help_styled(cmd, long, style).unwrap_or_default();
    if matches!(cmd.name, "build" | "run") {
        page.push_str(CODEGEN_HELP);
    }
    let rows = page.lines().map(|row| {
        let mut row = row.to_owned();
        for name in SINGLE_DASH {
            // Drop one dash and widen the gap after the flag, so descriptions stay aligned.
            if let Some(at) = row.find(&format!("--{name}")) {
                row.remove(at);
                let gap = row[at..].find("  ").map_or(row.len(), |gap| at + gap);
                row.insert(gap, ' ');
            }
        }
        row
    });
    rows.collect::<Vec<_>>().join("\n")
}

/// A rendered parse failure, under the driver's usage-error code.
pub fn failure(argv: &[&OsStr], error: &usage_rs::Error<'static, '_>) -> String {
    if let usage_rs::Error::MissingSubcommand = error {
        let page = help(Tsllvm::command(), false, usage_rs::help::Style::PLAIN);
        return format!("error[TSL0001]: expected a command\n{page}\n");
    }
    let message = usage_rs::render_failure_plain(Tsllvm::spec(), argv, error);
    let message = message.strip_prefix("error:").unwrap_or(&message);
    let message = format!("error[TSL0001]:{message}");
    SINGLE_DASH.iter().fold(message, |text, name| {
        text.replace(&format!("--{name}"), &format!("-{name}"))
    })
}

/// A shell completion script for every visible command, flag and choice.
pub fn completions(shell: Shell) -> String {
    let commands = Tsllvm::spec()
        .root
        .subcommands
        .iter()
        .filter(|command| !command.hide);
    let names = commands
        .clone()
        .map(|command| command.cmd.name)
        .collect::<Vec<_>>()
        .join(" ");
    let mut script = match shell {
        Shell::Bash => "_tsllvm() {\n  local cur=\"${COMP_WORDS[COMP_CWORD]}\" words candidate\n  case \"${COMP_WORDS[1]}\" in\n".to_owned(),
        Shell::Zsh => format!("_tsllvm() {{\n  local -a subcommands candidates\n  subcommands=({names} -h --help)\n  if (( CURRENT == 2 )); then compadd -a subcommands; return; fi\n  case \"${{words[2]}}\" in\n"),
        Shell::Fish => "complete -c tsllvm -n '__fish_use_subcommand' -f -l help -s h\n".to_owned(),
    };
    for command in commands {
        let (name, about) = (command.cmd.name, command.about.unwrap_or_default());
        let seen = format!("complete -c tsllvm -n '__fish_seen_subcommand_from {name}'");
        let mut fish = format!(
            "complete -c tsllvm -n '__fish_use_subcommand' -f -a {name} -d '{about}'\n{seen} -s h -l help\n"
        );
        let mut words = vec!["-h".to_owned(), "--help".to_owned()];
        for flag in command.flags.iter().filter(|flag| !flag.hide) {
            let shorts = flag
                .flag
                .shorts
                .iter()
                .map(|short| ('s', (*short as char).to_string()));
            let longs = flag.flag.longs.iter().map(|long| {
                (
                    if SINGLE_DASH.contains(long) { 'o' } else { 'l' },
                    long.to_string(),
                )
            });
            fish.push_str(&seen);
            for (kind, spelling) in shorts.chain(longs) {
                fish.push_str(&format!(" -{kind} {spelling}"));
                words.push(format!(
                    "{}{spelling}",
                    if kind == 'l' { "--" } else { "-" }
                ));
            }
            fish.push_str(if flag.flag.takes_value { " -r\n" } else { "\n" });
        }
        let choices: Vec<_> = command
            .args
            .iter()
            .flat_map(|arg| arg.choices)
            .copied()
            .collect();
        if !choices.is_empty() {
            fish.push_str(&format!("{seen} -f -a '{}'\n", choices.join(" ")));
        }
        words.extend(choices.iter().map(|choice| choice.to_string()));
        let words = words.join(" ");
        script.push_str(&match shell {
            Shell::Bash => format!("    {name}) words='{words}' ;;\n"),
            Shell::Zsh => format!("    {name}) candidates=({words}) ;;\n"),
            Shell::Fish => fish,
        });
    }
    script.push_str(&match shell {
        // macOS ships Bash 3.2, which does not have mapfile.
        Shell::Bash => format!("  esac\n  if (( COMP_CWORD == 1 )); then words='{names} -h --help'; fi\n  COMPREPLY=()\n  while IFS= read -r candidate; do COMPREPLY+=(\"$candidate\"); done < <(compgen -W \"$words\" -- \"$cur\")\n}}\ncomplete -o default -F _tsllvm tsllvm\n"),
        Shell::Zsh => "  esac\n  compadd -a candidates || _files\n}\ncompdef _tsllvm tsllvm\n".to_owned(),
        Shell::Fish => String::new(),
    });
    script
}
