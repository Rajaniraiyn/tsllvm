//! A native require.resolve value over build-time filename results.

use super::*;
use crate::modules::{Graph, ModuleId, RequireResolution};

pub(super) fn emit(out: &mut String, graph: &Graph, order: &[ModuleId], flow: &mut ErrorFlow) {
    let function = flow.add_functions(std::iter::once(2));
    flow.seed(Flow::Global("cjs.resolve".into()), Fact::Function(function));
    flow.seed(Flow::Result(function), Fact::Primitive);
    flow.seed(Flow::Exception(function, None), Fact::Error);
    FunctionBuilder::closure("cjs.resolve").begin(out);
    out.push_str(concat!(
        r#"    %module = "#,
        dyn_op_name!(Capture),
        r#" %self, 0 : !dyn.value
    %argument = "#,
        dyn_op_name!(Arg),
        r#" %args, %argc, 0
    %specifier = "#,
        dyn_op_name!(CommonJSValidateResolve),
        r#" %argument
    %invalid = "#,
        dyn_op_name!(IsException),
        r#" %specifier
    cf.cond_br %invalid, ^error(%specifier : !dyn.value), ^options
  ^options:
    %option = "#,
        dyn_op_name!(Arg),
        r#" %args, %argc, 1
    %nil = "#,
        dyn_op_name!(IsNullish),
        r#" %option
    cf.cond_br %nil, ^filename, ^paths
  ^paths:
    %pathsKey = "#,
        dyn_op_name!(String),
        r#" "paths"
    %configured = "#,
        dyn_op_name!(ObjectGet),
        r#" %option, %pathsKey
    %pathFailed = "#,
        dyn_op_name!(IsException),
        r#" %configured
    cf.cond_br %pathFailed, ^error(%configured : !dyn.value), ^check_options
  ^check_options:
    %undefined = "#,
        dyn_op_name!(Undefined),
        r#"
    %default = "#,
        dyn_op_name!(Binary),
        r#" seq %configured, %undefined
    %useDefault = "#,
        dyn_op_name!(Truthy),
        r#" %default
    cf.cond_br %useDefault, ^filename, ^unsupported_paths
  ^unsupported_paths:
    "#,
        dyn_op_name!(ThrowError),
        r#" EvalError, "require.resolve() paths are outside the closed-world build"
    "#,
        dyn_op_name!(ReturnException),
        r#"
  ^filename:
    %key = "#,
        dyn_op_name!(String),
        r#" "filename"
    %filename = "#,
        dyn_op_name!(ObjectGet),
        r#" %module, %key
    %failed = "#,
        dyn_op_name!(IsException),
        r#" %filename
    cf.cond_br %failed, ^error(%filename : !dyn.value), ^dispatch
  ^dispatch:
"#
    ));
    for &id in order {
        if !graph.is_commonjs(id) || graph.require_resolutions(id).next().is_none() {
            continue;
        }
        let filename = mlir_str(graph.filename(id).unwrap_or_default().as_bytes());
        let _ = writeln!(
            out,
            r#"    %file{id} = {dyn_op_string} {filename}
    %same{id} = {dyn_op_binary} seq %filename, %file{id}
    %known{id} = {dyn_op_truthy} %same{id}
    cf.cond_br %known{id}, ^resolve{id}, ^next{id}
  ^resolve{id}:
    %resolved{id} = func.call @mod{id}.resolve(%module, %specifier) : (!dyn.value, !dyn.value) -> !dyn.value
    return %resolved{id} : !dyn.value
  ^next{id}:"#,
            dyn_op_string = crate::dyn_ops::DynOp::String,
            dyn_op_binary = crate::dyn_ops::DynOp::Binary,
            dyn_op_truthy = crate::dyn_ops::DynOp::Truthy
        );
    }
    out.push_str(concat!(
        r#"    "#,
        dyn_op_name!(ThrowError),
        r#" EvalError, "require.resolve() specifier is outside the closed-world build"
    "#,
        dyn_op_name!(ReturnException),
        r#"
  ^error(%exception: !dyn.value):
    return %exception : !dyn.value
"#
    ));
    FunctionBuilder::end(out, None);
    for &id in order {
        if graph.is_commonjs(id) && graph.require_resolutions(id).next().is_some() {
            emit_paths(out, graph, id);
        }
    }
}

fn emit_paths(out: &mut String, graph: &Graph, id: ModuleId) {
    FunctionBuilder::dyn_value(&format!("mod{id}.resolve"))
        .arguments("%module: !dyn.value, %specifier: !dyn.value")
        .begin(out);
    for (index, (name, path)) in graph.require_resolutions(id).enumerate() {
        let name = mlir_str(name.as_bytes());
        let _ = writeln!(
            out,
            r#"    %name{index} = {dyn_op_string} {name}
    %same{index} = {dyn_op_binary} seq %specifier, %name{index}
    %matches{index} = {dyn_op_truthy} %same{index}
    cf.cond_br %matches{index}, ^path{index}, ^next{index}
  ^path{index}:"#,
            dyn_op_string = crate::dyn_ops::DynOp::String,
            dyn_op_binary = crate::dyn_ops::DynOp::Binary,
            dyn_op_truthy = crate::dyn_ops::DynOp::Truthy
        );
        let _ = match path {
            RequireResolution::Found(path) => {
                let path = mlir_str(path.as_bytes());
                writeln!(
                    out,
                    "    %value{index} = {dyn_op_string} {path}",
                    dyn_op_string = crate::dyn_ops::DynOp::String
                )
            }
            RequireResolution::Missing => {
                writeln!(
                    out,
                    "    %value{index} = {dyn_op_common_jsmissing} %module, %specifier",
                    dyn_op_common_jsmissing = crate::dyn_ops::DynOp::CommonJSMissing
                )
            }
            RequireResolution::PackageError { code, message } => {
                let code = mlir_str(code.as_bytes());
                let message = mlir_str(message.as_bytes());
                writeln!(
                    out,
                    "    %code{index} = {dyn_op_string} {code}\n    %message{index} = {dyn_op_string} {message}\n    %value{index} = {dyn_op_common_jspackage_error} %code{index}, %message{index}",
                    dyn_op_string = crate::dyn_ops::DynOp::String,
                    dyn_op_common_jspackage_error = crate::dyn_ops::DynOp::CommonJSPackageError
                )
            }
        };
        let _ = writeln!(
            out,
            "    return %value{index} : !dyn.value\n  ^next{index}:"
        );
    }
    out.push_str(concat!(
        "    ",
        dyn_op_name!(ThrowError),
        " EvalError, \"require.resolve() specifier is outside the closed-world build\"\n    ",
        dyn_op_name!(ReturnException),
        "\n"
    ));
    FunctionBuilder::end(out, None);
}
