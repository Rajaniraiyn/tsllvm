//! A native require.resolve value over build-time filename results.

use super::*;
use crate::modules::{Graph, ModuleId, RequireResolution};

pub(super) fn emit(out: &mut String, graph: &Graph, order: &[ModuleId], flow: &mut ErrorFlow) {
    let function = flow.add_functions(std::iter::once(2));
    flow.seed(Flow::Global("cjs.resolve".into()), Fact::Function(function));
    flow.seed(Flow::Result(function), Fact::Primitive);
    flow.seed(Flow::Exception(function, None), Fact::Error);
    out.push_str(
        r#"func.func @cjs.resolve(%self: !dyn.value, %receiver: !dyn.value, %args: !dyn.args, %argc: i64, %new_target: !dyn.value) -> !dyn.value {
    %module = dyn.capture %self, 0 : !dyn.value
    %argument = dyn.arg %args, %argc, 0
    %specifier = dyn.cjs.validate_resolve %argument
    %invalid = dyn.is_exception %specifier
    cf.cond_br %invalid, ^error(%specifier : !dyn.value), ^options
  ^options:
    %option = dyn.arg %args, %argc, 1
    %nil = dyn.is_nullish %option
    cf.cond_br %nil, ^filename, ^paths
  ^paths:
    %pathsKey = dyn.string "paths"
    %configured = dyn.object.get %option, %pathsKey
    %pathFailed = dyn.is_exception %configured
    cf.cond_br %pathFailed, ^error(%configured : !dyn.value), ^check_options
  ^check_options:
    %undefined = dyn.undefined
    %default = dyn.binary seq %configured, %undefined
    %useDefault = dyn.truthy %default
    cf.cond_br %useDefault, ^filename, ^unsupported_paths
  ^unsupported_paths:
    dyn.throw_error EvalError, "require.resolve() paths are outside the closed-world build"
    dyn.return_exception
  ^filename:
    %key = dyn.string "filename"
    %filename = dyn.object.get %module, %key
    %failed = dyn.is_exception %filename
    cf.cond_br %failed, ^error(%filename : !dyn.value), ^dispatch
  ^dispatch:
"#,
    );
    for &id in order {
        if !graph.is_commonjs(id) || graph.require_resolutions(id).next().is_none() {
            continue;
        }
        let filename = mlir_str(
            graph
                .metadata(id, "filename")
                .unwrap_or_default()
                .as_bytes(),
        );
        let _ = writeln!(
            out,
            r#"    %file{id} = dyn.string {filename}
    %same{id} = dyn.binary seq %filename, %file{id}
    %known{id} = dyn.truthy %same{id}
    cf.cond_br %known{id}, ^resolve{id}, ^next{id}
  ^resolve{id}:
    %resolved{id} = func.call @mod{id}.resolve(%module, %specifier) : (!dyn.value, !dyn.value) -> !dyn.value
    return %resolved{id} : !dyn.value
  ^next{id}:"#
        );
    }
    out.push_str(
        r#"    dyn.throw_error EvalError, "require.resolve() specifier is outside the closed-world build"
    dyn.return_exception
  ^error(%exception: !dyn.value):
    return %exception : !dyn.value
}
"#,
    );
    for &id in order {
        if graph.is_commonjs(id) && graph.require_resolutions(id).next().is_some() {
            emit_paths(out, graph, id);
        }
    }
}

fn emit_paths(out: &mut String, graph: &Graph, id: ModuleId) {
    let _ = writeln!(
        out,
        "func.func @mod{id}.resolve(%module: !dyn.value, %specifier: !dyn.value) -> !dyn.value {{"
    );
    for (index, (name, path)) in graph.require_resolutions(id).enumerate() {
        let name = mlir_str(name.as_bytes());
        let _ = writeln!(
            out,
            r#"    %name{index} = dyn.string {name}
    %same{index} = dyn.binary seq %specifier, %name{index}
    %matches{index} = dyn.truthy %same{index}
    cf.cond_br %matches{index}, ^path{index}, ^next{index}
  ^path{index}:"#
        );
        let _ = match path {
            RequireResolution::Found(path) => {
                let path = mlir_str(path.as_bytes());
                writeln!(out, "    %value{index} = dyn.string {path}")
            }
            RequireResolution::Missing => {
                writeln!(
                    out,
                    "    %value{index} = dyn.cjs.missing %module, %specifier"
                )
            }
            RequireResolution::PackageError { code, message } => {
                let code = mlir_str(code.as_bytes());
                let message = mlir_str(message.as_bytes());
                writeln!(
                    out,
                    "    %code{index} = dyn.string {code}\n    %message{index} = dyn.string {message}\n    %value{index} = dyn.cjs.package_error %code{index}, %message{index}"
                )
            }
        };
        let _ = writeln!(
            out,
            "    return %value{index} : !dyn.value\n  ^next{index}:"
        );
    }
    out.push_str(
        "    dyn.throw_error EvalError, \"require.resolve() specifier is outside the closed-world build\"\n    dyn.return_exception\n}\n",
    );
}
