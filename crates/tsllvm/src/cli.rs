//! Command-line syntax shared by parsing, help, and shell completion.

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Command {
    Build,
    Run,
    Check,
    Parse,
    EmitMlir,
    Completions,
}

impl Command {
    const ALL: &[Self] = &[
        Self::Build,
        Self::Run,
        Self::Check,
        Self::Parse,
        Self::EmitMlir,
        Self::Completions,
    ];

    fn name(self) -> &'static str {
        match self {
            Self::Build => "build",
            Self::Run => "run",
            Self::Check => "check",
            Self::Parse => "parse",
            Self::EmitMlir => "emit-mlir",
            Self::Completions => "completions",
        }
    }

    fn usage(self) -> &'static str {
        match self {
            Self::Build => "<file> [options]",
            Self::Run => "[options] <file> [args...]",
            Self::Check | Self::EmitMlir => "[--] <file>",
            Self::Parse => "[options] [--] <file>...",
            Self::Completions => "<bash|fish|zsh>",
        }
    }

    fn description(self) -> &'static str {
        match self {
            Self::Build => "Compile JavaScript or TypeScript to native artifacts",
            Self::Run => "Build and run a program, forwarding arguments after the input",
            Self::Check => "Check module resolution and front-end compilation",
            Self::Parse => "Check syntax and early errors; --batch reads JSON lines",
            Self::EmitMlir => "Print dyn-dialect MLIR",
            Self::Completions => "Print shell completions",
        }
    }

    pub fn parse(name: &str) -> Option<Self> {
        Self::ALL
            .iter()
            .copied()
            .find(|command| command.name() == name)
    }

    pub fn needs_backend(self) -> bool {
        matches!(self, Self::Build | Self::Run)
    }

    fn flags(self) -> impl Iterator<Item = &'static Spec> {
        FLAGS
            .iter()
            .filter(move |flag| flag.commands.contains(&self))
    }

    pub fn help(self) -> String {
        let mut help = format!(
            "usage: tsllvm {} {}\n\n{}\n\nOptions:\n",
            self.name(),
            self.usage(),
            self.description()
        );
        for flag in self.flags() {
            let mut label = flag.names.join(", ");
            if let Some(value) = flag.value {
                label.push(' ');
                label.push_str(value);
            }
            help.push_str(&format!("  {label:<25} {}\n", flag.description));
        }
        if self.needs_backend() {
            help.push_str("\nCode generation options (-C key=value):\n");
            for option in CODEGEN {
                let label = format!("{}={}", option.key, option.value);
                help.push_str(&format!("  {label:<31} {}\n", option.description));
            }
        }
        help.push_str("  --                        End option processing");
        help
    }
}

pub fn help() -> String {
    let mut help = String::from("usage: tsllvm <command> [options]\n\nCommands:\n");
    for command in Command::ALL {
        help.push_str(&format!(
            "  {:<14} {}\n",
            command.name(),
            command.description()
        ));
    }
    help.push_str(
        "\nRun tsllvm <command> --help for options.\n\n\
Exit status 1 indicates a compile failure. Status 2 indicates a usage or I/O error.\n\
The run command exits with the program's status (128 + signal on Unix).",
    );
    help
}

use Command::{Build, Parse, Run};
const ALL: &[Command] = Command::ALL;
const BUILD: &[Command] = &[Build];
const NATIVE: &[Command] = &[Build, Run];
const PARSE: &[Command] = &[Parse];

struct Spec {
    flag: Flag,
    commands: &'static [Command],
    names: &'static [&'static str],
    value: Option<&'static str>,
    joined: bool,
    forward: bool,
    description: &'static str,
}

macro_rules! flags {
    ($($flag:ident: $commands:ident, [$($name:literal),+], $value:expr, $joined:literal, $forward:literal, $description:literal;)*) => {
        #[derive(Clone, Copy, Debug, PartialEq, Eq)]
        pub enum Flag { $($flag,)* }
        const FLAGS: &[Spec] = &[$(Spec {
            flag: Flag::$flag, commands: $commands, names: &[$($name),+], value: $value,
            joined: $joined, forward: $forward, description: $description,
        },)*];
    };
}

flags! {
    Help: ALL, ["-h", "--help"], None, false, false, "Show this help";
    Module: PARSE, ["--module"], None, false, false, "Parse as an ECMAScript module";
    Strict: PARSE, ["--strict"], None, false, false, "Parse in strict mode";
    Batch: PARSE, ["--batch"], None, false, false, "Read JSON lines with path, module and strict fields";
    Output: BUILD, ["-o"], Some("<path>"), true, false, "Output path or base path; - writes one non-linked artifact to stdout";
    Kind: BUILD, ["--kind"], Some("<kind>"), false, false, "Default artifact: exe (default), object, staticlib, dylib";
    Emit: BUILD, ["--emit"], Some("<kinds>"), false, false, "Comma-separated: tokens,ast,dyn,mlir-llvm,llvm-ir,bc,asm,obj,exe,staticlib,dylib,h";
    Optimization: NATIVE, ["-O"], Some("<level>"), true, false, "Optimization level: 0, 1, 2 (default), 3, s, z";
    RuntimeLink: NATIVE, ["--runtime-link"], Some("<mode>"), false, false, "Runtime link mode: auto (default), bitcode, precompiled";
    Script: NATIVE, ["--script"], None, false, false, "Compile an ECMAScript script outside the Node module wrapper";
    Test262Host: NATIVE, ["--test262-host"], None, false, false, "Install the Test262 host object before evaluation";
    Target: NATIVE, ["--target"], Some("<triple>"), false, false, "LLVM target triple";
    Sysroot: NATIVE, ["--sysroot"], Some("<path>"), false, false, "Target headers and libraries";
    Debug: NATIVE, ["-g"], None, false, false, "Emit source debug information (debuginfo=2)";
    Codegen: NATIVE, ["-C"], Some("<key=value>"), true, false, "Set a code generation option listed below";
    Pipeline: NATIVE, ["--pipeline"], Some("<pipeline>"), false, false, "Replace the MLIR pass pipeline";
    Mlir: NATIVE, ["-Xmlir"], Some("<opt>"), false, true, "Pass one option to MLIR";
    Llvm: NATIVE, ["-Xllvm"], Some("<opt>"), false, true, "Pass one option to LLVM";
    Archiver: BUILD, ["--archiver"], Some("<path>"), false, false, "Archiver for static libraries (default ar or TSLLVM_AR)";
    Linker: NATIVE, ["--linker"], Some("<path>"), false, false, "Linker compiler driver (default cc or TSLLVM_CC)";
    Search: NATIVE, ["-L"], Some("<dir>"), true, false, "Add a native library search directory";
    Library: NATIVE, ["-l"], Some("<lib>"), true, false, "Link a native library; use static= or dylib= to specify a kind";
    FfiLink: NATIVE, ["--ffi-link"], Some("<path>"), false, false, "Bind literal node:ffi opens through the native linker";
    LinkArg: NATIVE, ["--link-arg"], Some("<arg>"), false, true, "Pass an argument to the linker compiler driver";
    XLinker: NATIVE, ["-Xlinker"], Some("<arg>"), false, true, "Pass an argument to the native linker";
    Static: NATIVE, ["--static"], None, false, false, "Link a static executable";
    Dynamic: NATIVE, ["--dynamic"], None, false, false, "Use dynamic linking for an executable (default)";
    Pie: NATIVE, ["--pie"], None, false, false, "Link a position-independent executable";
    NoPie: NATIVE, ["--no-pie"], None, false, false, "Disable position-independent executable linking";
    Sections: NATIVE, ["--gc-sections"], None, false, false, "Split function/data sections and prune unused sections";
    Strip: NATIVE, ["--strip"], None, false, false, "Strip symbols from the executable";
    KeepTemps: NATIVE, ["--keep-temps"], Some("<dir>"), false, false, "Save intermediates in a private subdirectory";
    TimePhases: NATIVE, ["--time-phases"], None, false, false, "Print one JSON phase timing record in nanoseconds on stderr";
    TimePasses: NATIVE, ["--time-passes"], None, false, false, "Report MLIR and LLVM pass timings";
    Print: NATIVE, ["--print"], Some("<report>"), false, false, "Print reports to stderr: passes or size";
    Verbose: NATIVE, ["-v"], None, false, false, "Print build stages and tool invocations";
}

struct CodegenSpec {
    #[cfg(feature = "backend")]
    id: Codegen,
    key: &'static str,
    value: &'static str,
    description: &'static str,
}

macro_rules! codegen {
    ($($id:ident: $key:literal, $value:literal, $description:literal;)*) => {
        #[cfg(feature = "backend")]
        #[derive(Clone, Copy)]
        pub enum Codegen { $($id,)* }
        const CODEGEN: &[CodegenSpec] = &[$(CodegenSpec {
            #[cfg(feature = "backend")]
            id: Codegen::$id,
            key: $key,
            value: $value,
            description: $description,
        },)*];
    };
}

codegen! {
    DebugInfo: "debuginfo", "0|1|2", "Emit no debug info, line tables, or full debug scopes";
    IntlLocales: "intl-locales", "all|<locales>", "Select a prepared Intl locale profile";
    TargetCpu: "target-cpu", "<cpu>", "Target CPU";
    TargetFeature: "target-feature", "<features>", "Comma-separated LLVM target features, such as +avx2";
    Relocation: "relocation-model", "pic|static", "LLVM relocation model";
    CodeModel: "code-model", "<model>", "LLVM code model";
    ValueEncoding: "value-encoding", "nanbox|jsc", "Boxed value layout (default nanbox)";
    KeepBuiltins: "keep-builtins", "reachable|all", "Runtime reachability profile (default reachable)";
    StableOwnData: "stable-own-data", "on|off", "Reuse proven stable data snapshots (default on)";
    HotColdSplitting: "hot-cold-splitting", "on|off", "Outline cold LLVM regions in optimized builds (default off)";
}

#[cfg(feature = "backend")]
impl Codegen {
    pub fn parse(option: &str) -> Result<(Self, &str), String> {
        let (key, value) = option
            .split_once('=')
            .filter(|(_, value)| !value.is_empty())
            .ok_or("-C requires key=value")?;
        let spec = CODEGEN
            .iter()
            .find(|spec| spec.key == key)
            .ok_or_else(|| format!("unknown -C option: {key}"))?;
        Ok((spec.id, value))
    }
}

pub struct Args<'a> {
    pub flags: Vec<(Flag, &'a str)>,
    pub inputs: Vec<&'a str>,
    pub rest: &'a [String],
    pub positional: bool,
}

impl<'a> Args<'a> {
    pub fn parse(command: Command, args: &'a [String]) -> Result<Self, String> {
        let mut parsed = Self {
            flags: Vec::new(),
            inputs: Vec::new(),
            rest: &[],
            positional: false,
        };
        let mut iter = args.iter().enumerate();
        while let Some((index, arg)) = iter.next() {
            if !parsed.positional && arg == "--" {
                parsed.positional = true;
            } else if parsed.positional || !arg.starts_with('-') || arg == "-" {
                parsed.inputs.push(arg);
                if command == Run {
                    parsed.rest = &args[index + 1..];
                    break;
                }
            } else {
                let (spec, name, attached) = FLAGS
                    .iter()
                    .find_map(|spec| {
                        spec.names.iter().find_map(|&name| {
                            let rest = arg.strip_prefix(name)?;
                            if rest.is_empty() {
                                Some((spec, name, None))
                            } else if let Some(value) = rest.strip_prefix('=') {
                                Some((spec, name, Some(value)))
                            } else if spec.joined {
                                Some((spec, name, Some(rest)))
                            } else {
                                None
                            }
                        })
                    })
                    .ok_or_else(|| format!("unknown option: {arg}"))?;
                if !spec.commands.contains(&command) {
                    return Err(format!(
                        "{name} is unavailable for tsllvm {}",
                        command.name()
                    ));
                }
                let value = if spec.value.is_some() {
                    attached
                        .or_else(|| {
                            iter.next()
                                .map(|(_, value)| value.as_str())
                                .filter(|value| {
                                    spec.forward || *value == "-" || !value.starts_with('-')
                                })
                        })
                        .filter(|value| !value.is_empty())
                        .ok_or_else(|| format!("{name} requires a value"))?
                } else {
                    if attached.is_some() {
                        return Err(format!("{name} takes no value"));
                    }
                    ""
                };
                parsed.flags.push((spec.flag, value));
                if spec.flag == Flag::Help {
                    break;
                }
            }
        }
        Ok(parsed)
    }

    pub fn has(&self, flag: Flag) -> bool {
        self.flags.iter().any(|(id, _)| *id == flag)
    }

    pub fn input(&self) -> Result<&'a str, String> {
        match self.inputs.as_slice() {
            [path] => Ok(path),
            _ => Err("expected exactly one input file".into()),
        }
    }
}

fn completion_options(command: Command) -> Vec<&'static str> {
    let mut options: Vec<_> = command
        .flags()
        .flat_map(|flag| flag.names.iter().copied())
        .collect();
    if command == Command::Completions {
        options.extend(["bash", "fish", "zsh"]);
    }
    options
}

pub fn completions(shell: &str) -> Result<String, String> {
    let mut script = String::new();
    let commands = Command::ALL
        .iter()
        .map(|cmd| cmd.name())
        .collect::<Vec<_>>()
        .join(" ");
    match shell {
        "bash" => {
            script.push_str("_tsllvm() {\n  local cur=\"${COMP_WORDS[COMP_CWORD]}\" words candidate\n  case \"${COMP_WORDS[1]}\" in\n");
            for &command in Command::ALL {
                script.push_str(&format!(
                    "    {}) words='{}' ;;\n",
                    command.name(),
                    completion_options(command).join(" ")
                ));
            }
            script.push_str(&format!(
                "  esac\n  if (( COMP_CWORD == 1 )); then words='{commands} -h --help'; fi\n",
            ));
            // macOS ships Bash 3.2, which does not have mapfile.
            script.push_str("  COMPREPLY=()\n  while IFS= read -r candidate; do COMPREPLY+=(\"$candidate\"); done < <(compgen -W \"$words\" -- \"$cur\")\n}\ncomplete -o default -F _tsllvm tsllvm\n");
        }
        "zsh" => {
            script.push_str("_tsllvm() {\n  local -a subcommands candidates\n");
            script.push_str(&format!("  subcommands=({commands} -h --help)\n"));
            script.push_str("  if (( CURRENT == 2 )); then compadd -a subcommands; return; fi\n  case \"${words[2]}\" in\n");
            for &command in Command::ALL {
                script.push_str(&format!(
                    "    {}) candidates=({}) ;;\n",
                    command.name(),
                    completion_options(command).join(" ")
                ));
            }
            script
                .push_str("  esac\n  compadd -a candidates || _files\n}\ncompdef _tsllvm tsllvm\n");
        }
        "fish" => {
            script.push_str("complete -c tsllvm -n '__fish_use_subcommand' -f -l help -s h\n");
            for command in Command::ALL {
                let name = command.name();
                script.push_str(&format!(
                    "complete -c tsllvm -n '__fish_use_subcommand' -f -a {name} -d '{}'\n",
                    command.description()
                ));
                for flag in command.flags() {
                    let mut args = String::new();
                    for name in flag.names {
                        if let Some(long) = name.strip_prefix("--") {
                            args.push_str(&format!(" -l {long}"));
                        } else if name.len() == 2 {
                            args.push_str(&format!(" -s {}", &name[1..]));
                        } else {
                            args.push_str(&format!(" -o {}", &name[1..]));
                        }
                    }
                    if flag.value.is_some() {
                        args.push_str(" -r");
                    }
                    script.push_str(&format!(
                        "complete -c tsllvm -n '__fish_seen_subcommand_from {name}'{args}\n"
                    ));
                }
            }
            script.push_str("complete -c tsllvm -n '__fish_seen_subcommand_from completions' -f -a 'bash fish zsh'\n");
        }
        _ => {
            return Err(format!(
                "unknown shell: {shell}; expected bash, fish or zsh"
            ));
        }
    }
    Ok(script)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn registry_drives_flag_syntax_and_help() {
        for command in Command::ALL.iter().copied() {
            for spec in FLAGS {
                for name in spec.names {
                    let args = vec![match spec.value {
                        Some(_) => format!("{name}=example"),
                        None => (*name).into(),
                    }];
                    let parsed = Args::parse(command, &args);
                    if spec.commands.contains(&command) {
                        assert_eq!(
                            parsed.unwrap().flags,
                            [(spec.flag, spec.value.map_or("", |_| "example"))],
                            "{name}"
                        );
                        assert!(command.help().contains(name));
                    } else {
                        assert!(parsed.is_err(), "{name}");
                    }
                }
            }
        }

        let run = [
            "-O3",
            "-Ckeep-builtins=all",
            "-Xllvm",
            "-stats",
            "--",
            "-file.js",
            "--help",
        ]
        .map(String::from);
        let parsed = Args::parse(Run, &run).unwrap();
        assert_eq!(parsed.input().unwrap(), "-file.js");
        assert_eq!(parsed.rest, ["--help"]);
        assert_eq!(
            parsed.flags,
            [
                (Flag::Optimization, "3"),
                (Flag::Codegen, "keep-builtins=all"),
                (Flag::Llvm, "-stats")
            ]
        );
        assert!(Args::parse(Build, &["--target".into(), "-v".into()]).is_err());
        assert!(Args::parse(Build, &["--strip=yes".into()]).is_err());
    }
}
