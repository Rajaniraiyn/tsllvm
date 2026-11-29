//! Materialize observed native functions and keep statically known calls direct.

use std::collections::{BTreeMap, BTreeSet};

use super::*;
use crate::modules::builtins::Intrinsic;

#[derive(Default)]
pub(super) struct IntrinsicValues {
    patched: BTreeSet<&'static str>,
    observed: BTreeMap<&'static str, Intrinsic>,
}

impl IntrinsicValues {
    pub(super) fn observe(&mut self, name: &'static str, intrinsic: Intrinsic) {
        self.observed.insert(name, intrinsic);
    }

    pub(super) fn emit(&self, out: &mut String) {
        for name in &self.patched {
            let _ = writeln!(out, "dyn.global @builtin.console.{name}.replacement");
            let _ = writeln!(out, "dyn.global @builtin.console.{name}.invalidated");
        }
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
                "func.func @{symbol}.entry(%self: !dyn.value, %receiver: !dyn.value, %args: !dyn.args, %argc: i64, %new_target: !dyn.value) -> !dyn.value {{"
            );
            let _ = writeln!(
                out,
                "    dyn.print_args %args, %argc{}",
                intrinsic.attribute()
            );
            out.push_str("    %status = dyn.console.status\n    return %status : !dyn.value\n}\n");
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

    pub(super) fn console_may_change(&self, name: &str) -> bool {
        self.m
            .linked
            .is_some_and(|linked| linked.graph.console_may_change(name))
    }

    fn console_override(&mut self, name: &'static str) -> (String, String) {
        self.flow.intrinsics.patched.insert(name);
        let base = format!("builtin.console.{name}");
        let flag = self.op(format!("dyn.global_ref @{base}.invalidated"));
        let invalidated = self.op(format!("dyn.load {flag}"));
        let condition = self.truthy(&invalidated);
        let reference = self.op(format!("dyn.global_ref @{base}.replacement"));
        let replacement = self.op(format!("dyn.load {reference}"));
        self.flow.connect(
            Flow::Global(format!("{base}.replacement")),
            self.value_flow(&replacement),
        );
        (condition, replacement)
    }

    pub(super) fn console_member_value(
        &mut self,
        name: &'static str,
        intrinsic: Intrinsic,
        mutable: bool,
    ) -> String {
        if !mutable || !self.console_may_change(name) {
            return self.intrinsic_value(name, intrinsic);
        }
        let (condition, replacement) = self.console_override(name);
        let patched = self.block();
        let original = self.block();
        let join = self.block();
        self.term(format!("cf.cond_br {condition}, {patched}, {original}"));
        self.start(&patched);
        self.term(format!("cf.br {join}({replacement} : !dyn.value)"));
        self.start(&original);
        let native = self.intrinsic_value(name, intrinsic);
        self.term(format!("cf.br {join}({native} : !dyn.value)"));
        let result = self.start_with_arg(&join);
        for source in [replacement, native] {
            self.flow
                .connect(self.value_flow(&source), self.value_flow(&result));
        }
        result
    }

    pub(super) fn assign_console_member(
        &mut self,
        assignment: &AssignmentExpression<'_>,
    ) -> Result<Option<String>> {
        let Some(member) = assignment.left.as_member_expression() else {
            return Ok(None);
        };
        let Some((name, _, true)) = self.member_intrinsic(member)? else {
            return Ok(None);
        };
        if assignment.operator != AssignmentOperator::Assign {
            return unsupported(
                assignment.span,
                "compound assignment to a built-in console method",
            );
        }
        if self.m.linked.is_none() {
            return unsupported(
                assignment.span,
                "replacing a built-in console method without a module graph",
            );
        }
        let value = self.expr(&assignment.right)?;
        self.flow.intrinsics.patched.insert(name);
        let base = format!("builtin.console.{name}");
        self.store_global(&format!("{base}.replacement"), &value);
        let flag = self.op("dyn.bool true".into());
        self.store_global(&format!("{base}.invalidated"), &flag);
        Ok(Some(value))
    }

    pub(super) fn guarded_intrinsic_call(
        &mut self,
        name: &'static str,
        intrinsic: Intrinsic,
        call: &CallExpression<'_>,
        eval: impl FnOnce(&mut Self, &mut Vec<String>) -> Result<()>,
    ) -> Result<String> {
        // Resolve the callee before evaluating arguments, which can themselves
        // replace the method. The call uses the value captured at this site.
        let (condition, replacement) = self.console_override(name);
        let mut args = Vec::with_capacity(call.arguments.len());
        eval(self, &mut args)?;
        let patched = self.block();
        let original = self.block();
        let join = self.block();
        self.term(format!("cf.cond_br {condition}, {patched}, {original}"));
        self.start(&original);
        let native = self.emit_intrinsic_call(intrinsic, args.clone(), call);
        self.term(format!("cf.br {join}({native} : !dyn.value)"));
        self.start(&patched);
        self.flow
            .builtin_receiver(self.value_flow(&replacement), call.span);
        let receiver = self.undefined();
        let label = self.callee_label(&call.callee);
        let dynamic = self.op(format!(
            "dyn.invoke {replacement}, {receiver}({}) {label}",
            args.join(", ")
        ));
        self.check_call(&dynamic, None, &replacement, &args, call.span);
        self.term(format!("cf.br {join}({dynamic} : !dyn.value)"));
        let result = self.start_with_arg(&join);
        for source in [native, dynamic] {
            self.flow
                .connect(self.value_flow(&source), self.value_flow(&result));
        }
        Ok(result)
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
        if args.iter().all(|arg| self.string_bounds.contains_key(arg)) {
            return self.undefined();
        }
        let status = self.op("dyn.console.status".into());
        self.check_console_exception(&status);
        status
    }
}
