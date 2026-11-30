use std::path::PathBuf;
use std::process::ExitCode;
use tsllvm::driver::{BuildOptions, BuildTimings, Emit, Kind, RuntimeLink, build_timed};
use tsllvm_backend::OptLevel;

const HELP: &str = "\
usage: tsllvm build <file> [options]
  -o <path>              Output file, or base path for multiple artifacts
                         Use - for one non-executable artifact on stdout
  --runtime-link <mode>  Runtime link mode: auto, bitcode, precompiled
  --script               Parse an ECMAScript script outside the Node module wrapper
  --test262-host         Install the Test262 host object before evaluation
  --kind exe|obj         Default output kind (exe)
  --emit=<kinds>         dyn,mlir-llvm,llvm-ir,llvm-bc,asm,obj,exe
  -O0…-O3, -Os, -Oz      Optimization level (default -O2)
  --target <triple>      LLVM target
  --sysroot <path>       Headers and libraries for the target
  -C <key=value>         target-cpu, target-feature, relocation-model, code-model,
                         value-encoding=nanbox|jsc, keep-builtins=reachable|all,
                         intl-locales=all|<comma-separated locale list>
  --pipeline <pipeline>  Replace the MLIR pass pipeline
  -Xmlir <opt>           Pass an option to MLIR
  -Xllvm <opt>           Pass an option to LLVM
  --linker <path>        Linker compiler driver (default cc or TSLLVM_CC)
  -L <dir>               Add a library search directory
  -l [static=|dylib=]lib Link a native library
  --ffi-link <path>      Bind literal node:ffi opens of this path through the linker
  --link-arg <arg>       Pass an argument to the linker compiler driver
  -Xlinker <arg>         Pass an argument directly to the native linker
  --static              Link a static executable
  --pie, --no-pie        Control position-independent executable linking
  --gc-sections         Enable function/data sections and linker GC
  --strip               Strip symbols from the executable
  --keep-temps <dir>    Save intermediates in a private subdirectory of <dir>
  --time-phases         Emit one JSON timing record (nanoseconds) on stderr
  --time-passes         Report MLIR and LLVM pass timings
  --print=passes        Print the selected MLIR and LLVM pass pipelines
  -v                    Print build stages and tool invocations
  --                    End option processing
  -h, --help            Show this help";

const RUN_HELP: &str = "\nusage: tsllvm run [build options] <file> [args...]\n\
Build and execute <file>. Options before <file> follow tsllvm build --help,\n\
except -o, --kind and --emit. Arguments after <file> go to the program.";

pub fn run(args: &[String]) -> ExitCode {
    if matches!(args, [arg] if arg == "-h" || arg == "--help") {
        println!("{HELP}");
        return ExitCode::SUCCESS;
    }
    let invocation = match parse(args, false) {
        Ok(invocation) => invocation,
        Err(e) => return super::usage_error(&e, HELP),
    };
    report(invocation.build(invocation.output.as_deref()))
}

pub fn run_program(args: &[String]) -> ExitCode {
    if matches!(args, [arg] if arg == "-h" || arg == "--help") {
        println!("{RUN_HELP}");
        return ExitCode::SUCCESS;
    }
    let invocation = match parse(args, true) {
        Ok(invocation) => invocation,
        Err(e) => return super::usage_error(&e, RUN_HELP),
    };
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

// Short options can have a joined value, while long and -X options accept
// --flag=value or consume one following token. Only passthroughs consume an
// unescaped leading dash, because it belongs to the downstream tool.
fn flag(arg: &str) -> (&str, Option<&str>) {
    for short in ["-o", "-O", "-C", "-L", "-l"] {
        if let Some(rest) = arg.strip_prefix(short).filter(|rest| !rest.is_empty()) {
            return (short, Some(rest.strip_prefix('=').unwrap_or(rest)));
        }
    }
    arg.split_once('=')
        .map_or((arg, None), |(name, value)| (name, Some(value)))
}

fn parse(args: &[String], run: bool) -> Result<Invocation<'_>, String> {
    let mut input = None;
    let mut output = None;
    let mut opts = BuildOptions::default();
    if let Some(mode) = std::env::var_os("TSLLVM_RUNTIME_LINK") {
        opts.runtime_link =
            runtime_link(mode.to_str().ok_or("TSLLVM_RUNTIME_LINK must be UTF-8")?)?;
    }
    let mut time_phases = false;
    let mut iter = args.iter().enumerate();
    let mut program_args = &args[args.len()..];
    let mut positional = false;
    while let Some((index, arg)) = iter.next() {
        let arg = arg.as_str();
        if !positional && arg == "--" {
            positional = true;
            continue;
        }
        if positional || !arg.starts_with('-') || arg == "-" {
            if input.replace(PathBuf::from(arg)).is_some() {
                return Err("build requires exactly one input file".into());
            }
            if run {
                program_args = &args[index + 1..];
                break;
            }
            continue;
        }

        let (name, attached) = flag(arg);
        if run && matches!(name, "-o" | "--kind" | "--emit") {
            return Err(format!("{name} is only supported by build"));
        }
        let mut value = || {
            attached
                .or_else(|| {
                    iter.next().map(|(_, next)| next.as_str()).filter(|next| {
                        *next == "-"
                            || !next.starts_with('-')
                            || matches!(name, "-Xmlir" | "-Xllvm" | "--link-arg" | "-Xlinker")
                    })
                })
                .filter(|s| !s.is_empty())
                .ok_or_else(|| format!("{name} requires a value"))
        };
        match name {
            "-o" => output = Some(PathBuf::from(value()?)),
            "-O" => {
                opts.codegen.optimization = match value()? {
                    "0" => OptLevel::O0,
                    "1" => OptLevel::O1,
                    "2" => OptLevel::O2,
                    "3" => OptLevel::O3,
                    "s" => OptLevel::Os,
                    "z" => OptLevel::Oz,
                    other => return Err(format!("unknown optimization level: -O{other}")),
                };
            }
            "--kind" => {
                opts.kind = match value()? {
                    "exe" => Kind::Exe,
                    "obj" => Kind::Obj,
                    kind @ ("staticlib" | "cdylib") => {
                        return Err(format!(
                            "--kind={kind} requires C exports, which are unsupported"
                        ));
                    }
                    other => return Err(format!("unknown output kind: {other}")),
                };
            }
            "--emit" => {
                for kind in value()?.split(',') {
                    let kind = Emit::parse(kind)?;
                    if !opts.emit.contains(&kind) {
                        opts.emit.push(kind);
                    }
                }
            }
            "--keep-temps" => opts.keep_temps = Some(PathBuf::from(value()?)),
            "--runtime-link" => opts.runtime_link = runtime_link(value()?)?,
            "--script" if attached.is_none() => opts.script = true,
            "--test262-host" if attached.is_none() => opts.test262_host = true,
            "--target" => opts.target = Some(value()?.into()),
            "--sysroot" => opts.sysroot = Some(PathBuf::from(value()?)),
            "--pipeline" => opts.codegen.pipeline = Some(value()?.into()),
            "-C" => codegen_option(&mut opts, value()?)?,
            "-Xmlir" | "-Xllvm" => opts.codegen.arguments.push(value()?.into()),
            "--linker" => opts.link.linker = Some(PathBuf::from(value()?)),
            "-L" => opts.link.inputs.push(format!("-L{}", value()?)),
            "-l" => library(&mut opts.link.inputs, value()?)?,
            "--ffi-link" => opts.link.ffi_paths.push(value()?.into()),
            "--link-arg" => opts.link.inputs.push(value()?.into()),
            "-Xlinker" => opts
                .link
                .inputs
                .extend(["-Xlinker".into(), value()?.into()]),
            "--print" => {
                if value()? != "passes" {
                    return Err("--print supports only passes".into());
                }
                opts.codegen.print_passes = true;
            }
            "--time-phases" if attached.is_none() => time_phases = true,
            "--time-passes" if attached.is_none() => opts.codegen.time_passes = true,
            "-v" if attached.is_none() => opts.codegen.verbose = true,
            "--static" if attached.is_none() => opts.link.static_link = true,
            "--pie" | "--no-pie" if attached.is_none() => opts.link.pie = Some(name == "--pie"),
            "--strip" if attached.is_none() => opts.link.strip = true,
            "--gc-sections" if attached.is_none() => opts.codegen.sections = true,
            _ => return Err(format!("unknown flag: {arg}")),
        }
    }
    let input = input.ok_or("expected an input file")?;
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
    let (key, value) = option
        .split_once('=')
        .filter(|(_, value)| !value.is_empty())
        .ok_or("-C requires key=value")?;
    let codegen = &mut opts.codegen;
    match key {
        "value-encoding" => codegen.value_encoding = value.parse()?,
        "intl-locales" => {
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

        "target-cpu" => codegen.target_cpu = Some(value.into()),
        "target-feature" => {
            let features = codegen.target_features.get_or_insert_with(String::new);
            if !features.is_empty() {
                features.push(',');
            }
            features.push_str(value);
        }
        "relocation-model" => codegen.relocation_model = Some(value.into()),
        "code-model" => codegen.code_model = Some(value.into()),
        "stable-own-data" => {
            codegen.disable_stable_own_data = match value {
                "on" => false,
                "off" => true,
                _ => return Err("-C stable-own-data expects on or off".into()),
            };
        }
        "keep-builtins" => {
            codegen.keep_builtins = match value {
                "all" => true,
                "reachable" => false,
                _ => return Err("-C keep-builtins expects reachable or all".into()),
            };
        }
        _ => return Err(format!("unknown -C option: {key}")),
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
