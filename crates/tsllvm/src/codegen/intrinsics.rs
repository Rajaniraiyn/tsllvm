//! Materialize observed native functions and keep statically known calls direct.

use std::collections::BTreeMap;

use super::*;
use crate::modules::builtins::Intrinsic;

#[derive(Default)]
pub(super) struct IntrinsicValues {
    observed: BTreeMap<&'static str, Intrinsic>,
}

impl IntrinsicValues {
    pub(super) fn observe(&mut self, name: &'static str, intrinsic: Intrinsic) {
        self.observed.insert(name, intrinsic);
    }

    pub(super) fn emit(&self, out: &mut String) {
        for (&name, &intrinsic) in &self.observed {
            let symbol = format!("builtin.console.{name}");
            let _ = writeln!(out, "dyn.global @{symbol}.slot");
            let _ = writeln!(out, "func.func @{symbol}.get() -> !dyn.value {{");
            let _ = writeln!(out, "    %slot = dyn.global_ref @{symbol}.slot");
            out.push_str("    %old = dyn.load %slot\n    %exists = dyn.truthy %old\n    cf.cond_br %exists, ^done(%old : !dyn.value), ^create\n  ^create:\n");
            let _ = writeln!(
                out,
                "    %fn = dyn.closure @{symbol}.entry, \"{name}\", \"function () {{ [native code] }}\", 0, false () : () -> !dyn.value"
            );
            out.push_str("    dyn.store %fn, %slot\n    cf.br ^done(%fn : !dyn.value)\n  ^done(%value: !dyn.value):\n    return %value : !dyn.value\n}\n");
            let _ = writeln!(
                out,
                "func.func @{symbol}.entry(%self: !dyn.value, %receiver: !dyn.value, %args: !dyn.args, %argc: i64) -> !dyn.value {{"
            );
            let _ = writeln!(
                out,
                "    dyn.print_args %args, %argc{}",
                intrinsic.attribute()
            );
            out.push_str("    %undefined = dyn.undefined\n    return %undefined : !dyn.value\n}\n");
        }
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn intrinsic_value(&mut self, name: &'static str, intrinsic: Intrinsic) -> String {
        self.flow.intrinsics.observe(name, intrinsic);
        let value = self.op(format!(
            "func.call @builtin.console.{name}.get() : () -> !dyn.value"
        ));
        self.flow
            .seed(self.value_flow(&value), Fact::Intrinsic(intrinsic));
        value
    }

    pub(super) fn emit_intrinsic_call(
        &mut self,
        intrinsic: Intrinsic,
        mut args: Vec<String>,
        call: &CallExpression<'_>,
    ) -> String {
        let inspected = intrinsic.inspected(args.len());
        self.observe_console_arguments(&args[inspected.clone()], &call.arguments[inspected]);
        args.truncate(intrinsic.consumed(args.len()));
        self.line(format!(
            "dyn.print({}){}",
            args.join(", "),
            intrinsic.attribute()
        ));
        self.undefined()
    }
}
