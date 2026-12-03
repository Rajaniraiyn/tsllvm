//! Lazily materialize null-prototype namespace objects with live export getters.

use std::collections::BTreeSet;

use super::*;
use crate::modules::{Graph, LinkedBinding, ModuleId};

#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
pub(in crate::codegen) struct Namespace {
    pub id: ModuleId,
    pub require_facade: bool,
}

impl Namespace {
    pub(super) fn symbol(self) -> String {
        if self.require_facade {
            format!("mod{}.require_namespace", self.id)
        } else {
            format!("mod{}.namespace", self.id)
        }
    }
}

pub(super) fn emit_namespaces(out: &mut String, graph: &Graph, flow: &mut ErrorFlow) {
    let mut emitted = BTreeSet::new();
    while let Some(namespace) = flow.namespaces.difference(&emitted).next().copied() {
        emitted.insert(namespace);
        let mut body = String::new();
        emit_namespace(&mut body, graph, flow, namespace);
        Location::Named("module namespace").template(out, &body);
    }
}

fn emit_namespace(out: &mut String, graph: &Graph, flow: &mut ErrorFlow, ns: Namespace) {
    let symbol = ns.symbol();
    let namespace_flow = Flow::Global(symbol.clone());
    flow.new_object(namespace_flow.clone());
    let entries = graph.namespace_entries(ns.id, ns.require_facade);
    let fresh_facade = ns.require_facade && graph.has_esm_require_record(ns.id);
    let _ = writeln!(
        out,
        "{dyn_op_global} @{symbol}.slot",
        dyn_op_global = crate::dyn_ops::DynOp::Global
    );
    FunctionBuilder::dyn_value(&format!("{symbol}.get")).begin(out);
    let _ = writeln!(
        out,
        "    %slot = {dyn_op_global_ref} @{symbol}.slot",
        dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef
    );
    out.push_str(concat!(
        "    %old = ",
        dyn_op_name!(Load),
        " %slot\n    %exists = ",
        dyn_op_name!(Truthy),
        " %old\n    cf.cond_br %exists, ^done(%old : !dyn.value), ^create\n  ^create:\n"
    ));
    let finish = concat!(
        "    ",
        dyn_op_name!(Store),
        " %namespace, %slot\n    cf.br ^done(%namespace : !dyn.value)\n  ^done(%value: !dyn.value):\n    return %value : !dyn.value\n"
    );
    if fresh_facade {
        let _ = writeln!(
            out,
            "    %namespace = func.call @{symbol}.create() : () -> !dyn.value"
        );
        out.push_str(finish);
        FunctionBuilder::end(out, None);
        FunctionBuilder::dyn_value(&format!("{symbol}.create")).begin(out);
    }
    out.push_str(concat!(
        "    %namespace = ",
        dyn_op_name!(NamespaceNew),
        "\n"
    ));
    for (index, (key, binding)) in entries.iter().enumerate() {
        let attr = mlir_str(key.as_bytes());
        let _ = writeln!(
            out,
            "    %key{index} = {dyn_op_string} {attr}",
            dyn_op_string = crate::dyn_ops::DynOp::String
        );
        if binding.is_some() {
            let _ = writeln!(
                out,
                "    {dyn_op_namespace_export} %namespace, %key{index}, @{symbol}.export{index}",
                dyn_op_namespace_export = crate::dyn_ops::DynOp::NamespaceExport
            );
        } else {
            let _ = writeln!(
                out,
                "    {dyn_op_namespace_marker} %namespace, %key{index}",
                dyn_op_namespace_marker = crate::dyn_ops::DynOp::NamespaceMarker
            );
        }
    }
    if fresh_facade {
        out.push_str("    return %namespace : !dyn.value\n");
    } else {
        out.push_str(finish);
    }
    FunctionBuilder::end(out, None);
    for (index, (key, binding)) in entries.iter().enumerate() {
        let Some(binding) = binding else { continue };
        FunctionBuilder::dyn_value(&format!("{symbol}.export{index}")).begin(out);
        let (value, value_flow) = match binding {
            LinkedBinding::Slot { slot, lexical_name } => {
                let name = slot.symbol();
                let _ = writeln!(
                    out,
                    "    %slot = {dyn_op_global_ref} @{name}\n    %value = {dyn_op_load} %slot",
                    dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef,
                    dyn_op_load = crate::dyn_ops::DynOp::Load
                );
                let value = if let Some(lexical_name) = lexical_name {
                    let _ = writeln!(
                        out,
                        "    %binding = {dyn_op_check_init} %value, {}",
                        mlir_str(lexical_name.as_bytes()),
                        dyn_op_check_init = crate::dyn_ops::DynOp::CheckInit
                    );
                    "%binding"
                } else {
                    "%value"
                };
                (value, Flow::Global(name))
            }
            LinkedBinding::Namespace(id) | LinkedBinding::RequireNamespace(id) => {
                let nested = Namespace {
                    id: *id,
                    require_facade: matches!(binding, LinkedBinding::RequireNamespace(_)),
                };
                flow.namespaces.insert(nested);
                let nested = nested.symbol();
                let _ = writeln!(
                    out,
                    "    %value = func.call @{nested}.get() : () -> !dyn.value"
                );
                ("%value", Flow::Global(nested))
            }
            LinkedBinding::BuiltinExport(id, _) | LinkedBinding::BuiltinObject(id) => {
                let slot = match binding {
                    LinkedBinding::BuiltinExport(_, slot) => *slot,
                    _ => 0,
                };
                let builtin = graph.builtin_descriptor(*id);
                let op = builtin.access(slot);
                let _ = writeln!(out, "    %value = {op}");
                let value = Flow::Global(format!("{symbol}.export{index}"));
                builtin_modules::connect_export(flow, builtin, slot, value.clone());
                ("%value", value)
            }
        };
        flow.write_property(
            Some(key.as_bytes()),
            Some(namespace_flow.clone()),
            value_flow,
        );
        let _ = writeln!(out, "    return {value} : !dyn.value");
        FunctionBuilder::end(out, None);
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn namespace_value(&mut self, namespace: Namespace, span: Span) -> Result<String> {
        self.emit_namespace_call(namespace, span, "get")
    }

    pub(super) fn fresh_require_facade(&mut self, id: ModuleId, span: Span) -> Result<String> {
        self.emit_namespace_call(
            Namespace {
                id,
                require_facade: true,
            },
            span,
            "create",
        )
    }

    fn emit_namespace_call(
        &mut self,
        namespace: Namespace,
        span: Span,
        entry: &str,
    ) -> Result<String> {
        let linked = self.m.linked.expect("linked namespace");
        if !linked
            .graph
            .can_materialize_namespace(namespace.id, &mut std::collections::HashSet::new())
        {
            return unsupported(
                span,
                "escaping a module namespace containing a built-in module object",
            );
        }
        self.flow.namespaces.insert(namespace);
        let symbol = namespace.symbol();
        let value = self.op(format!("func.call @{symbol}.{entry}() : () -> !dyn.value"));
        self.flow
            .connect(Flow::Global(symbol), self.value_flow(&value));
        Ok(value)
    }
}
