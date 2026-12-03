//! Publish the CommonJS records visible during ESM linking, before evaluation.

use super::*;
use crate::modules::{Graph, ModuleId};

pub(in crate::codegen) fn emit(out: &mut String, graph: &Graph, order: &[ModuleId]) {
    for &id in order {
        let targets = graph.commonjs_prelink_targets(id);
        if targets.is_empty() {
            continue;
        }
        if graph.is_commonjs(id) {
            let filename = graph.filename(id).unwrap_or_default();
            emit_record(out, id, &mlir_str(filename.as_bytes()));
        }
        FunctionBuilder::dyn_value(&format!("mod{id}.link_cjs")).begin(out);
        for (index, target) in targets.into_iter().enumerate() {
            let _ = writeln!(
                out,
                r#"    %linked{index} = func.call @mod{target}.prelink() : () -> !dyn.value
    %failed{index} = {dyn_op_is_exception} %linked{index}
    cf.cond_br %failed{index}, ^error(%linked{index} : !dyn.value), ^next{index}
  ^next{index}:"#,
                dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
            );
        }
        out.push_str(
            concat!("    %void = ", dyn_op_name!(Undefined), "\n    return %void : !dyn.value\n  ^error(%exception: !dyn.value):\n    return %exception : !dyn.value\n"),
        );
        FunctionBuilder::end(out, None);
    }
}

fn emit_record(out: &mut String, id: ModuleId, filename: &str) {
    let _ = writeln!(
        out,
        "{dyn_op_global} @mod{id}.prelinked",
        dyn_op_global = crate::dyn_ops::DynOp::Global
    );
    FunctionBuilder::dyn_value(&format!("mod{id}.prelink")).begin(out);
    let _ = writeln!(
        out,
        r#"    %void = {dyn_op_undefined}
    %slot = {dyn_op_global_ref} @mod{id}.prelinked
    %linked = {dyn_op_load} %slot
    %ready = {dyn_op_truthy} %linked
    cf.cond_br %ready, ^done, ^lookup
  ^lookup:
    %cache = func.call @cjs.cache.get() : () -> !dyn.value
    %filename = {dyn_op_string} {filename}
    %record = {dyn_op_object_get} %cache, %filename
    %lookupFailed = {dyn_op_is_exception} %record
    cf.cond_br %lookupFailed, ^error(%record : !dyn.value), ^present
  ^present:
    %exists = {dyn_op_truthy} %record
    cf.cond_br %exists, ^mark, ^create
  ^create:
    %wrapper = func.call @mod{id}.open(%void) : (!dyn.value) -> !dyn.value
    %openFailed = {dyn_op_is_exception} %wrapper
    cf.cond_br %openFailed, ^error(%wrapper : !dyn.value), ^publish
  ^publish:
    %key = {dyn_op_string} "module"
    %module = {dyn_op_object_get} %wrapper, %key
    %staged = {dyn_op_common_jsstage_wrapper} %module, %wrapper
    %published = {dyn_op_object_set} %cache, %filename, %module, 1
    %writeFailed = {dyn_op_is_exception} %published
    cf.cond_br %writeFailed, ^error(%published : !dyn.value), ^mark
  ^mark:
    %yes = {dyn_op_bool} true
    {dyn_op_store} %yes, %slot
    cf.br ^done
  ^done:
    return %void : !dyn.value
  ^error(%exception: !dyn.value):
    return %exception : !dyn.value"#,
        dyn_op_undefined = crate::dyn_ops::DynOp::Undefined,
        dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef,
        dyn_op_load = crate::dyn_ops::DynOp::Load,
        dyn_op_truthy = crate::dyn_ops::DynOp::Truthy,
        dyn_op_string = crate::dyn_ops::DynOp::String,
        dyn_op_object_get = crate::dyn_ops::DynOp::ObjectGet,
        dyn_op_is_exception = crate::dyn_ops::DynOp::IsException,
        dyn_op_common_jsstage_wrapper = crate::dyn_ops::DynOp::CommonJSStageWrapper,
        dyn_op_object_set = crate::dyn_ops::DynOp::ObjectSet,
        dyn_op_bool = crate::dyn_ops::DynOp::Bool,
        dyn_op_store = crate::dyn_ops::DynOp::Store
    );
    FunctionBuilder::end(out, None);
}

pub(in crate::codegen) fn emit_gate(out: &mut String, id: ModuleId, failure: &str, next: &str) {
    let _ = writeln!(
        out,
        r#"    %linkedCjs = func.call @mod{id}.link_cjs() : () -> !dyn.value
    %linkFailed = {dyn_op_is_exception} %linkedCjs
    cf.cond_br %linkFailed, {failure}, {next}
  {next}:"#,
        dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
    );
}
