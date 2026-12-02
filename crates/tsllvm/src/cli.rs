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
use usage_rs::{ArgGroup, Args, Cli, Subcommands, ValueEnum};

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
    pub args: Vec<OsString>,
}

/// Options shared by `build` and `run`.
#[derive(Args)]
pub struct Native {
    /// Optimization level (default 2)
    #[usage(
        short = 'O',
        value_name = "LEVEL",
        choices("0", "1", "2", "3", "s", "z")
    )]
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
    #[usage(long)]
    pub script: bool,
    /// Install the Test262 host object before evaluation
    #[usage(long = "test262-host")]
    pub test262_host: bool,
    /// LLVM target triple
    #[usage(long, value_name = "TRIPLE")]
    pub target: Option<String>,
    /// Target headers and libraries
    #[usage(long, value_name = "PATH")]
    pub sysroot: Option<PathBuf>,
    /// Emit source debug information (debuginfo=2)
    #[usage(short = 'g')]
    pub debug: bool,
    /// Set a code generation option listed below
    #[usage(short = 'C', value_name = "KEY=VALUE")]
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
    /// Add a native library search directory
    #[usage(short = 'L', value_name = "DIR")]
    pub search: Vec<String>,
    /// Link a native library; use static= or dylib= to specify a kind
    #[usage(short = 'l', value_name = "LIB")]
    pub library: Vec<Library>,
    /// Bind literal node:ffi opens through the native linker
    #[usage(long = "ffi-link", value_name = "PATH")]
    pub ffi_link: Vec<String>,
    /// Pass an argument to the linker compiler driver
    #[usage(long = "link-arg", value_name = "ARG", allow_hyphen_values)]
    pub link_arg: Vec<String>,
    /// Pass an argument to the native linker
    #[usage(long = "Xlinker", value_name = "ARG", allow_hyphen_values)]
    pub xlinker: Vec<String>,
    #[usage(arg_group)]
    pub link_mode: Vec<LinkMode>,
    #[usage(arg_group)]
    pub pie: Vec<Pie>,
    /// Split function/data sections and prune unused sections
    #[usage(long = "gc-sections")]
    pub gc_sections: bool,
    /// Strip symbols from the executable
    #[usage(long)]
    pub strip: bool,
    /// Save intermediates in a private subdirectory
    #[usage(long = "keep-temps", value_name = "DIR")]
    pub keep_temps: Option<PathBuf>,
    /// Print one JSON phase timing record in nanoseconds on stderr
    #[usage(long = "time-phases")]
    pub time_phases: bool,
    /// Report MLIR and LLVM pass timings
    #[usage(long = "time-passes")]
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
    #[usage(long)]
    pub module: bool,
    /// Parse in strict mode
    #[usage(long)]
    pub strict: bool,
    /// Read JSON lines with path, module and strict fields
    #[usage(long, conflicts("--module", "--strict", "files"))]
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

#[derive(Clone, Copy, PartialEq, Eq, ArgGroup)]
#[usage(name = "link-mode", multiple)]
pub enum LinkMode {
    /// Link a static executable
    Static,
    /// Use dynamic linking for an executable (default)
    Dynamic,
}

#[derive(Clone, Copy, PartialEq, Eq, ArgGroup)]
#[usage(name = "pie", multiple)]
pub enum Pie {
    /// Link a position-independent executable
    Pie,
    /// Disable position-independent executable linking
    NoPie,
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

/// Look `value` up in `choices`, or name what `option` expects.
fn pick<T: Copy>(option: &str, value: &str, choices: &[(&str, T)]) -> Result<T, String> {
    let found = choices.iter().find(|(word, _)| *word == value);
    found.map(|(_, choice)| *choice).ok_or_else(|| {
        let words: Vec<_> = choices.iter().map(|(word, _)| *word).collect();
        format!("{option} expects {}", words.join(" or "))
    })
}

/// An `-O` level.
#[derive(Clone, Copy)]
pub struct Level(OptLevel);

impl FromStr for Level {
    type Err = String;

    fn from_str(level: &str) -> Result<Self, String> {
        use OptLevel::*;
        let levels = [
            ("0", O0),
            ("1", O1),
            ("2", O2),
            ("3", O3),
            ("s", Os),
            ("z", Oz),
        ];
        pick("-O", level, &levels).map(Self)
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

/// One `-C key=value` option.
pub enum Codegen {
    DebugInfo(DebugInfo),
    IntlLocales(String),
    TargetCpu(String),
    TargetFeature(String),
    RelocationModel(String),
    CodeModel(String),
    ValueEncoding(ValueEncoding),
    KeepBuiltins(bool),
    DisableStableOwnData(bool),
    HotColdSplitting(bool),
    Planned(Planned),
}

/// `-C` keys that open issues plan. The values are typed now and read when each lands.
#[expect(
    dead_code,
    reason = "Command::parked refuses these before a build reads them"
)]
pub enum Planned {
    /// Trap when an emitted LLVM fact does not hold.
    LlvmFacts(bool),
    /// Trap when a static memory fact does not hold.
    MemFacts(bool),
    /// Heap management strategy.
    Memory(Memory),
    /// Systems-profile allocation policy.
    Alloc(Alloc),
    /// Systems-profile uncaught-exception policy.
    Throw(Throw),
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

fn choice<T: usage_rs::spec::ValueEnum>(option: &str, value: &str) -> Result<T, String> {
    T::from_choice(value).ok_or_else(|| format!("{option} expects {}", T::CHOICES.join(" or ")))
}

impl FromStr for Codegen {
    type Err = String;

    fn from_str(option: &str) -> Result<Self, String> {
        let (key, value) = option
            .split_once('=')
            .filter(|(_, value)| !value.is_empty())
            .ok_or("-C requires key=value")?;
        let option = &format!("-C {key}");
        let on = &[("on", true), ("off", false)];
        let check = &[("off", false), ("check", true)];
        let text = value.to_owned();
        Ok(match key {
            "debuginfo" => Self::DebugInfo(pick(
                option,
                value,
                &[
                    ("0", DebugInfo::None),
                    ("1", DebugInfo::LineTables),
                    ("2", DebugInfo::Full),
                ],
            )?),
            "intl-locales" => {
                let tag = |tag: &str| {
                    tag.as_bytes().first().is_some_and(u8::is_ascii_alphabetic)
                        && tag.bytes().all(|c| c.is_ascii_alphanumeric() || c == b'-')
                };
                if value != "all" && !value.split(',').all(tag) {
                    return Err(
                        "-C intl-locales expects all or comma-separated language tags".into(),
                    );
                }
                Self::IntlLocales(text)
            }
            "target-cpu" => Self::TargetCpu(text),
            "target-feature" => Self::TargetFeature(text),
            "relocation-model" => Self::RelocationModel(text),
            "code-model" => Self::CodeModel(text),
            "value-encoding" => Self::ValueEncoding(value.parse()?),
            "keep-builtins" => {
                Self::KeepBuiltins(pick(option, value, &[("reachable", false), ("all", true)])?)
            }
            "stable-own-data" => Self::DisableStableOwnData(!pick(option, value, on)?),
            "hot-cold-splitting" => Self::HotColdSplitting(pick(option, value, on)?),
            "llvm-facts" => Self::Planned(Planned::LlvmFacts(pick(option, value, check)?)),
            "mem-facts" => Self::Planned(Planned::MemFacts(pick(option, value, check)?)),
            "memory" => Self::Planned(Planned::Memory(choice(option, value)?)),
            "alloc" => Self::Planned(Planned::Alloc(choice(option, value)?)),
            "throw" => Self::Planned(Planned::Throw(choice(option, value)?)),
            _ => return Err(format!("unknown -C option: {key}")),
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
                Codegen::Planned(Planned::LlvmFacts(_)) => Some(("-C llvm-facts", 722)),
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

/// Link inputs from different flags share one list in command-line order.
const LINK_INPUTS: &[&str] = &["L", "l", "link-arg", "Xlinker"];

/// The [`LINK_INPUTS`] flags in the order `argv` gives them.
pub fn link_order(argv: &[&OsStr]) -> Vec<&'static str> {
    let mut parser = usage_rs::Parser::new(Tsllvm::command(), argv);
    let mut names = Vec::new();
    while let Some(Ok(event)) = parser.next_event() {
        if let usage_rs::Event::Flag { flag, .. } = event {
            names.extend(LINK_INPUTS.iter().find(|name| **name == flag.name));
        }
    }
    names
}

impl Native {
    /// Driver options, with `link_order` from [`link_order`] on the same command line.
    pub fn options(&self, link_order: &[&str]) -> BuildOptions {
        let mut opts = BuildOptions {
            runtime_link: self.runtime_link.unwrap_or_default(),
            script: self.script,
            test262_host: self.test262_host,
            print_size: self.print.contains(&Report::Size),
            keep_temps: self.keep_temps.clone(),
            target: self.target.clone(),
            sysroot: self.sysroot.clone(),
            ..Default::default()
        };
        let codegen = &mut opts.codegen;
        codegen.optimization = self
            .optimization
            .map_or_else(Default::default, |level| level.0);
        if self.debug {
            codegen.debug_info = DebugInfo::Full;
        }
        codegen.pipeline = self.pipeline.clone();
        codegen.arguments = self.downstream.clone();
        codegen.print_passes = self.print.contains(&Report::Passes);
        codegen.time_passes = self.time_passes;
        codegen.verbose = self.verbose;
        codegen.sections = self.gc_sections;
        for option in &self.codegen {
            match option {
                Codegen::DebugInfo(level) => codegen.debug_info = *level,
                Codegen::IntlLocales(locales) => opts.intl_locales = Some(locales.clone()),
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
                Codegen::KeepBuiltins(all) => codegen.keep_builtins = *all,
                Codegen::DisableStableOwnData(off) => codegen.disable_stable_own_data = *off,
                Codegen::HotColdSplitting(on) => codegen.hot_cold_splitting = *on,
                Codegen::Planned(_) => unreachable!("Command::parked refuses planned options"),
            }
        }
        let link = &mut opts.link;
        link.linker = self.linker.clone();
        link.ffi_paths = self.ffi_link.clone();
        link.static_link = self.link_mode.last() == Some(&LinkMode::Static);
        link.pie = self.pie.last().map(|pie| *pie == Pie::Pie);
        link.strip = self.strip;
        let (mut search, mut library) = (self.search.iter(), self.library.iter());
        let (mut link_arg, mut xlinker) = (self.link_arg.iter(), self.xlinker.iter());
        for name in link_order {
            let inputs = match *name {
                "L" => search.next().map(|dir| vec![format!("-L{dir}")]),
                "l" => library.next().map(|library| library.0.clone()),
                "link-arg" => link_arg.next().map(|arg| vec![arg.clone()]),
                _ => xlinker
                    .next()
                    .map(|arg| vec!["-Xlinker".into(), arg.clone()]),
            };
            link.inputs.extend(inputs.into_iter().flatten());
        }
        opts
    }
}

impl Build {
    pub fn options(&self, link_order: &[&str]) -> BuildOptions {
        let mut opts = self.native.options(link_order);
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
