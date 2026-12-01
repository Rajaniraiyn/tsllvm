use crate::cli::{Args, Codegen, Flag};
use std::path::PathBuf;
use std::process::ExitCode;
use tsllvm::driver::{BuildOptions, BuildTimings, Emit, Kind, RuntimeLink, build_timed};
use tsllvm_backend::{DebugInfo, OptLevel};

pub fn run(args: Args<'_>, command: super::cli::Command) -> ExitCode {
    let invocation = match parse(args) {
        Ok(invocation) => invocation,
        Err(e) => return super::usage_error(&e, &command.help()),
    };
    if command == super::cli::Command::Build {
        return report(invocation.build(invocation.output.as_deref()));
    }
    let scratch = match tsllvm::driver::Scratch::new() {
        Ok(scratch) => scratch,
        Err(e) => return super::io_error(&e),
    };
    let exe = scratch.path().join(if cfg!(windows) {
        "program.exe"
    } else {
        "program"
    });
    if let Err(e) = invocation.build(Some(&exe)) {
        return report(Err(e));
    }
    match std::process::Command::new(&exe)
        .args(invocation.program_args)
        .status()
    {
        Ok(status) => {
            #[cfg(unix)]
            {
                use std::os::unix::process::ExitStatusExt;
                if let Some(signal) = status.signal() {
                    return ExitCode::from((128 + signal) as u8);
                }
            }
            ExitCode::from(status.code().unwrap_or(1) as u8)
        }
        Err(e) => super::io_error(&format!("{}: {e}", exe.display())),
    }
}

fn report(result: Result<(), tsllvm::driver::BuildError>) -> ExitCode {
    match result {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("{}", e.message);
            ExitCode::from(e.status)
        }
    }
}

struct Invocation<'a> {
    input: PathBuf,
    output: Option<PathBuf>,
    opts: BuildOptions,
    program_args: &'a [String],
    time_phases: bool,
}

impl Invocation<'_> {
    fn build(&self, output: Option<&std::path::Path>) -> Result<(), tsllvm::driver::BuildError> {
        let mut timings = BuildTimings::default();
        let result = build_timed(
            &self.input,
            output,
            &self.opts,
            self.time_phases.then_some(&mut timings),
        );
        if self.time_phases {
            let b = timings.backend;
            let record = serde_json::json!({
                "frontend": timings.frontend,
                "mlir_parse": b.mlir_parse,
                "mlir_passes": b.mlir_passes,
                "runtime_prepare": timings.runtime_prepare,
                "runtime_load": b.runtime_load,
                "llvm_translate": b.llvm_translate,
                "runtime_link": b.runtime_link,
                "llvm_opt": b.llvm_opt,
                "codegen": b.codegen,
                "system_link": timings.system_link,
            });
            eprintln!("tsllvm-time-ns: {record}");
        }
        result
    }
}

fn parse(args: Args<'_>) -> Result<Invocation<'_>, String> {
    let input = PathBuf::from(args.input()?);
    let mut output = None;
    let mut opts = BuildOptions::default();
    if let Some(mode) = std::env::var_os("TSLLVM_RUNTIME_LINK") {
        opts.runtime_link =
            runtime_link(mode.to_str().ok_or("TSLLVM_RUNTIME_LINK must be UTF-8")?)?;
    }
    let mut time_phases = false;
    let program_args = args.rest;
    for (flag, value) in args.flags {
        match flag {
            Flag::Output => output = Some(PathBuf::from(value)),
            Flag::Optimization => {
                opts.codegen.optimization = match value {
                    "0" => OptLevel::O0,
                    "1" => OptLevel::O1,
                    "2" => OptLevel::O2,
                    "3" => OptLevel::O3,
                    "s" => OptLevel::Os,
                    "z" => OptLevel::Oz,
                    other => return Err(format!("unknown optimization level: -O{other}")),
                };
            }
            Flag::Kind => {
                opts.kind = match value {
                    "exe" => Kind::Exe,
                    "obj" | "object" => Kind::Obj,
                    "staticlib" => Kind::Staticlib,
                    "dylib" | "cdylib" => Kind::Dylib,
                    other => return Err(format!("unknown output kind: {other}")),
                };
            }
            Flag::Emit => {
                for kind in value.split(',') {
                    let kind = Emit::parse(kind)?;
                    if !opts.emit.contains(&kind) {
                        opts.emit.push(kind);
                    }
                }
            }
            Flag::KeepTemps => opts.keep_temps = Some(PathBuf::from(value)),
            Flag::RuntimeLink => opts.runtime_link = runtime_link(value)?,
            Flag::Script => opts.script = true,
            Flag::Test262Host => opts.test262_host = true,
            Flag::Target => opts.target = Some(value.into()),
            Flag::Sysroot => opts.sysroot = Some(PathBuf::from(value)),
            Flag::Pipeline => opts.codegen.pipeline = Some(value.into()),
            Flag::Debug => opts.codegen.debug_info = DebugInfo::Full,
            Flag::Codegen => codegen_option(&mut opts, value)?,
            Flag::Mlir | Flag::Llvm => opts.codegen.arguments.push(value.into()),
            Flag::Archiver => opts.link.archiver = Some(PathBuf::from(value)),
            Flag::Linker => opts.link.linker = Some(PathBuf::from(value)),
            Flag::Search => opts.link.inputs.push(format!("-L{}", value)),
            Flag::Library => library(&mut opts.link.inputs, value)?,
            Flag::FfiLink => opts.link.ffi_paths.push(value.into()),
            Flag::LinkArg => opts.link.inputs.push(value.into()),
            Flag::XLinker => opts.link.inputs.extend(["-Xlinker".into(), value.into()]),
            Flag::Print => match value {
                "passes" => opts.codegen.print_passes = true,
                "size" => opts.print_size = true,
                _ => return Err(format!("unknown report: {value}; expected passes or size")),
            },
            Flag::TimePhases => time_phases = true,
            Flag::TimePasses => opts.codegen.time_passes = true,
            Flag::Verbose => opts.codegen.verbose = true,
            Flag::Static | Flag::Dynamic => opts.link.static_link = flag == Flag::Static,
            Flag::Pie | Flag::NoPie => opts.link.pie = Some(flag == Flag::Pie),
            Flag::Strip => opts.link.strip = true,
            Flag::Sections => opts.codegen.sections = true,
            Flag::Help | Flag::Module | Flag::Strict | Flag::Batch => unreachable!(),
        }
    }
    Ok(Invocation {
        input,
        output,
        opts,
        program_args,
        time_phases,
    })
}

fn runtime_link(mode: &str) -> Result<RuntimeLink, String> {
    match mode {
        "auto" => Ok(RuntimeLink::Auto),
        "bitcode" => Ok(RuntimeLink::Bitcode),
        "precompiled" => Ok(RuntimeLink::Precompiled),
        other => Err(format!("unknown runtime link mode: {other}")),
    }
}

fn codegen_option(opts: &mut BuildOptions, option: &str) -> Result<(), String> {
    let (key, value) = Codegen::parse(option)?;
    let codegen = &mut opts.codegen;
    match key {
        Codegen::DebugInfo => {
            codegen.debug_info = match value {
                "0" => DebugInfo::None,
                "1" => DebugInfo::LineTables,
                "2" => DebugInfo::Full,
                _ => return Err("-C debuginfo expects 0, 1, or 2".into()),
            };
        }
        Codegen::ValueEncoding => codegen.value_encoding = value.parse()?,
        Codegen::IntlLocales => {
            if value != "all"
                && !value.split(',').all(|tag| {
                    !tag.is_empty()
                        && tag.as_bytes()[0].is_ascii_alphabetic()
                        && tag.bytes().all(|c| c.is_ascii_alphanumeric() || c == b'-')
                })
            {
                return Err("-C intl-locales expects all or comma-separated language tags".into());
            }
            opts.intl_locales = Some(value.into());
        }

        Codegen::TargetCpu => codegen.target_cpu = Some(value.into()),
        Codegen::TargetFeature => {
            let features = codegen.target_features.get_or_insert_with(String::new);
            if !features.is_empty() {
                features.push(',');
            }
            features.push_str(value);
        }
        Codegen::Relocation => codegen.relocation_model = Some(value.into()),
        Codegen::CodeModel => codegen.code_model = Some(value.into()),
        Codegen::StableOwnData => {
            codegen.disable_stable_own_data = match value {
                "on" => false,
                "off" => true,
                _ => return Err("-C stable-own-data expects on or off".into()),
            };
        }
        Codegen::HotColdSplitting => {
            codegen.hot_cold_splitting = match value {
                "on" => true,
                "off" => false,
                _ => return Err("-C hot-cold-splitting expects on or off".into()),
            };
        }
        Codegen::KeepBuiltins => {
            codegen.keep_builtins = match value {
                "all" => true,
                "reachable" => false,
                _ => return Err("-C keep-builtins expects reachable or all".into()),
            };
        }
    }
    Ok(())
}

fn library(inputs: &mut Vec<String>, option: &str) -> Result<(), String> {
    let (kind, name) = option.split_once('=').unwrap_or(("", option));
    if name.is_empty()
        || !name
            .bytes()
            .all(|c| c.is_ascii_alphanumeric() || b"._+-".contains(&c))
    {
        return Err(format!("invalid library name: {name}"));
    }
    match kind {
        "" => inputs.push(format!("-l{name}")),
        "static" => inputs.push(format!("-l:lib{name}.a")),
        "dylib" => inputs.extend([
            "-Wl,--push-state,-Bdynamic".into(),
            format!("-l:lib{name}.so"),
            "-Wl,--pop-state".into(),
        ]),
        _ => return Err(format!("unknown library kind: {kind}")),
    }
    Ok(())
}
