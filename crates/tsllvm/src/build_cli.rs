use std::path::PathBuf;
use std::process::ExitCode;
use tsllvm::driver::{BuildOptions, Emit, Kind, build};
use tsllvm_backend::OptLevel;

const HELP: &str = "\
usage: tsllvm build <file> [options]
  -o <path>              Output file, or base path for multiple artifacts
  --script               Parse an ECMAScript script outside the Node module wrapper
  --kind exe|obj         Default output kind (exe)
  --emit=<kinds>         dyn,mlir-llvm,llvm-ir,llvm-bc,asm,obj,exe
  -O0…-O3, -Os, -Oz      Optimization level (default -O2)
  --target <triple>      LLVM target
  --sysroot <path>       Headers and libraries for the target
  -C <key=value>         target-cpu, target-feature, relocation-model, code-model,
                         value-encoding=nanbox|jsc
  --pipeline <pipeline>  Replace the MLIR pass pipeline
  -Xmlir <opt>           Pass an option to MLIR
  -Xllvm <opt>           Pass an option to LLVM
  --linker <path>        Linker compiler driver (default cc or TSLLVM_CC)
  -L <dir>               Add a library search directory
  -l [static=|dylib=]lib Link a native library
  --link-arg <arg>       Pass an argument to the linker compiler driver
  -Xlinker <arg>         Pass an argument directly to the native linker
  --static              Link a static executable
  --pie, --no-pie        Control position-independent executable linking
  --gc-sections         Enable function/data sections and linker GC
  --strip               Strip symbols from the executable
  --keep-temps <dir>    Save intermediate stages in this directory
  --time-passes         Report MLIR and LLVM pass timings
  --print=passes        Print the selected MLIR and LLVM pass pipelines
  -v                    Print build stages and tool invocations";

pub fn run(args: &[String]) -> ExitCode {
    if matches!(args, [arg] if arg == "-h" || arg == "--help") {
        println!("{HELP}");
        return ExitCode::SUCCESS;
    }
    let (input, output, opts) = match parse(args) {
        Ok(build) => build,
        Err(e) => {
            eprintln!("{e}\n{HELP}");
            return ExitCode::from(2);
        }
    };
    match build(&input, output.as_deref(), &opts) {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("{e}");
            ExitCode::FAILURE
        }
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

fn parse(args: &[String]) -> Result<(PathBuf, Option<PathBuf>, BuildOptions), String> {
    let mut input = None;
    let mut output = None;
    let mut opts = BuildOptions::default();
    let mut iter = args.iter().map(String::as_str);
    let mut positional = false;
    while let Some(arg) = iter.next() {
        if !positional && arg == "--" {
            positional = true;
            continue;
        }
        if positional || !arg.starts_with('-') || arg == "-" {
            if input.replace(PathBuf::from(arg)).is_some() {
                return Err("build requires exactly one input file".into());
            }
            continue;
        }

        let (name, attached) = flag(arg);
        let mut value = || {
            attached
                .or_else(|| {
                    iter.next().filter(|next| {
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
            "--script" if attached.is_none() => opts.script = true,
            "--target" => opts.target = Some(value()?.into()),
            "--sysroot" => opts.sysroot = Some(PathBuf::from(value()?)),
            "--pipeline" => opts.codegen.pipeline = Some(value()?.into()),
            "-C" => codegen_option(&mut opts, value()?)?,
            "-Xmlir" | "-Xllvm" => opts.codegen.arguments.push(value()?.into()),
            "--linker" => opts.link.linker = Some(PathBuf::from(value()?)),
            "-L" => opts.link.inputs.push(format!("-L{}", value()?)),
            "-l" => library(&mut opts.link.inputs, value()?)?,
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
            "--time-passes" if attached.is_none() => opts.codegen.time_passes = true,
            "-v" if attached.is_none() => opts.codegen.verbose = true,
            "--static" if attached.is_none() => opts.link.static_link = true,
            "--pie" | "--no-pie" if attached.is_none() => opts.link.pie = Some(name == "--pie"),
            "--strip" if attached.is_none() => opts.link.strip = true,
            "--gc-sections" if attached.is_none() => opts.codegen.sections = true,
            _ => return Err(format!("unknown flag: {arg}")),
        }
    }
    let input = input.ok_or("build requires an input file")?;
    Ok((input, output, opts))
}

fn codegen_option(opts: &mut BuildOptions, option: &str) -> Result<(), String> {
    let (key, value) = option
        .split_once('=')
        .filter(|(_, value)| !value.is_empty())
        .ok_or("-C requires key=value")?;
    let codegen = &mut opts.codegen;
    match key {
        "value-encoding" => codegen.value_encoding = value.parse()?,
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
