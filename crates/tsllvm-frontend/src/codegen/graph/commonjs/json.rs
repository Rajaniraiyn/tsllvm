//! JSON uses the ordinary CommonJS cache and the native JSON parser.

use super::*;
use crate::intrinsic_registry::{Member, global_member};

impl Module<'_, '_> {
    pub(in crate::codegen) fn emit_json_module(
        &self,
        out: &mut String,
        flow: &mut ErrorFlow,
        text: &str,
    ) {
        let linked = self.linked.expect("JSON module graph");
        let id = linked.id;
        let mut g = FnGen::new(self, 0, flow);
        let Member::Namespace(parse) = global_member("JSON", "parse").expect("JSON.parse") else {
            unreachable!("JSON.parse must be a namespace intrinsic")
        };
        let text = text.strip_prefix('\u{feff}').unwrap_or(text);
        let text = g.string(text.as_bytes());
        let parsed = g.op(format!(
            "{dyn_op_intrinsic_call} {parse} ({text})",
            dyn_op_intrinsic_call = crate::dyn_ops::DynOp::IntrinsicCall
        ));
        let parsed_failed = g.op(format!(
            "{dyn_op_is_exception} {parsed}",
            dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
        ));
        let failed = g.block();
        let success = g.block();
        g.term(format!("cf.cond_br {parsed_failed}, {failed}, {success}"));
        g.start(&failed);
        let error = g.op(dyn_op_name!(TakeException).into());
        let message_key = g.string(b"message");
        let original = g.object_get(&error, &message_key, Span::default());
        let filename = linked.graph.filename(id).unwrap_or_default();
        let prefix = g.string(format!("{filename}: ").as_bytes());
        let message = g.binary(BinOp::Addition, &prefix, &original);
        g.object_set(&error, &message_key, &message);
        g.line(format!(
            "{dyn_op_raise} {error}",
            dyn_op_raise = crate::dyn_ops::DynOp::Raise
        ));
        g.term(dyn_op_name!(ReturnException).into());
        g.flow.seed(Flow::Exception(g.body_id, None), Fact::Error);

        g.start(&success);
        let module = g.wrapper_get("module");
        g.define_data(&module, "exports", &parsed);
        let value = g.undefined();
        g.term(format!("return {value} : !dyn.value"));
        g.emit_exception_exit();
        FunctionBuilder::dyn_value(&format!("mod{id}.eval"))
            .arguments("%wrapper: !dyn.value, %receiver: !dyn.value")
            .write(out, &g.body);
    }
}
