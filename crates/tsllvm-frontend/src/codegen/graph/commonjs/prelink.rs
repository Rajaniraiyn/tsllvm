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
    %failed{index} = dyn.is_exception %linked{index}
    cf.cond_br %failed{index}, ^error(%linked{index} : !dyn.value), ^next{index}
  ^next{index}:"#,
            );
        }
        out.push_str(
            "    %void = dyn.undefined\n    return %void : !dyn.value\n  ^error(%exception: !dyn.value):\n    return %exception : !dyn.value\n",
        );
        FunctionBuilder::end(out, None);
    }
}

fn emit_record(out: &mut String, id: ModuleId, filename: &str) {
    let _ = writeln!(out, "dyn.global @mod{id}.prelinked");
    FunctionBuilder::dyn_value(&format!("mod{id}.prelink")).begin(out);
    let _ = writeln!(
        out,
        r#"    %void = dyn.undefined
    %slot = dyn.global_ref @mod{id}.prelinked
    %linked = dyn.load %slot
    %ready = dyn.truthy %linked
    cf.cond_br %ready, ^done, ^lookup
  ^lookup:
    %cache = func.call @cjs.cache.get() : () -> !dyn.value
    %filename = dyn.string {filename}
    %record = dyn.object.get %cache, %filename
    %lookupFailed = dyn.is_exception %record
    cf.cond_br %lookupFailed, ^error(%record : !dyn.value), ^present
  ^present:
    %exists = dyn.truthy %record
    cf.cond_br %exists, ^mark, ^create
  ^create:
    %wrapper = func.call @mod{id}.open(%void) : (!dyn.value) -> !dyn.value
    %openFailed = dyn.is_exception %wrapper
    cf.cond_br %openFailed, ^error(%wrapper : !dyn.value), ^publish
  ^publish:
    %key = dyn.string "module"
    %module = dyn.object.get %wrapper, %key
    %staged = dyn.cjs.stage_wrapper %module, %wrapper
    %published = dyn.object.set %cache, %filename, %module, 1
    %writeFailed = dyn.is_exception %published
    cf.cond_br %writeFailed, ^error(%published : !dyn.value), ^mark
  ^mark:
    %yes = dyn.bool true
    dyn.store %yes, %slot
    cf.br ^done
  ^done:
    return %void : !dyn.value
  ^error(%exception: !dyn.value):
    return %exception : !dyn.value"#,
    );
    FunctionBuilder::end(out, None);
}

pub(in crate::codegen) fn emit_gate(out: &mut String, id: ModuleId, failure: &str, next: &str) {
    let _ = writeln!(
        out,
        r#"    %linkedCjs = func.call @mod{id}.link_cjs() : () -> !dyn.value
    %linkFailed = dyn.is_exception %linkedCjs
    cf.cond_br %linkFailed, {failure}, {next}
  {next}:"#,
    );
}
