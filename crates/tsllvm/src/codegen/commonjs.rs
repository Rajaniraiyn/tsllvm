//! Native CommonJS activations. The loader caches the module record and each
//! invocation of the wrapper owns a fresh environment and initial exports.

use super::*;
use crate::modules;

pub(super) const PARAMS: &[&str] = &["exports", "__filename", "__dirname"];

impl Module<'_, '_> {
    pub(super) fn is_commonjs(&self) -> bool {
        self.linked.is_some_and(|m| m.graph.is_commonjs(m.id))
    }

    pub(super) fn emit_commonjs_loader(&self, out: &mut String, flow: &mut ErrorFlow) {
        let linked = self.linked.expect("CommonJS graph");
        let id = linked.id;
        let slot = modules::commonjs_module(id);
        let default = modules::default_name(id);
        let _ = writeln!(out, "dyn.global @{slot}");

        let mut open = FnGen::new(self, 0, flow);
        // This helper is a separate activation from the JS wrapper and init.
        open.body_id = self.function_base + self.fns.len() + 1;
        let wrapper = open.new_object();
        let module = open.new_object();
        let exports = open.new_object();
        open.define_data(&module, "exports", &exports);
        open.define_data(&wrapper, "module", &module);
        open.define_data(&wrapper, "exports", &exports);
        for (param, meta) in [("__filename", "filename"), ("__dirname", "dirname")] {
            let value = open.string(
                linked
                    .graph
                    .metadata(id, meta)
                    .unwrap_or_default()
                    .as_bytes(),
            );
            open.define_data(&wrapper, param, &value);
        }
        open.store_global(&slot, &module);
        open.term(format!("return {wrapper} : !dyn.value"));
        let _ = writeln!(
            out,
            "func.func @mod{id}.open() -> !dyn.value {{\n{}}}",
            open.body
        );

        let _ = writeln!(out, "func.func @mod{id}.load() -> !dyn.value {{");
        let _ = writeln!(out, "    %slot = dyn.global_ref @{slot}");
        out.push_str("    %current = dyn.load %slot\n    %loaded = dyn.truthy %current\n    cf.cond_br %loaded, ^exports(%current : !dyn.value), ^open\n  ^open:\n");
        let _ = writeln!(
            out,
            "    %wrapper = func.call @mod{id}.open() : () -> !dyn.value"
        );
        out.push_str(
            "    %key = dyn.string \"exports\"\n    %initial = dyn.object.get %wrapper, %key\n",
        );
        let _ = writeln!(
            out,
            "    %result = func.call @mod{id}.eval(%wrapper, %initial) : (!dyn.value, !dyn.value) -> !dyn.value"
        );
        out.push_str(
            r#"    %failed = dyn.is_exception %result
    cf.cond_br %failed, ^error, ^success
  ^error:
    %empty = dyn.undefined
    dyn.store %empty, %slot
    return %result : !dyn.value
  ^success:
    %module = dyn.load %slot
    cf.br ^exports(%module : !dyn.value)
  ^exports(%record: !dyn.value):
    %property = dyn.string "exports"
    %value = dyn.object.get %record, %property
    return %value : !dyn.value
}
"#,
        );

        let names = linked.graph.cjs_names(id);
        let _ = writeln!(out, "dyn.global @{default}\ndyn.global @mod{id}.imported");
        for index in 0..names.len() {
            let _ = writeln!(out, "dyn.global @{}", modules::commonjs_named(id, index));
        }
        let _ = writeln!(out, "func.func @mod{id}.import() -> !dyn.value {{");
        let _ = writeln!(
            out,
            "    %seen = dyn.global_ref @mod{id}.imported\n    %status = dyn.load %seen"
        );
        out.push_str(
            "    %done = dyn.truthy %status\n    cf.cond_br %done, ^done, ^load\n  ^load:\n",
        );
        let _ = writeln!(
            out,
            "    %result = func.call @mod{id}.load() : () -> !dyn.value\n    %failed = dyn.is_exception %result\n    cf.cond_br %failed, ^error, ^save\n  ^save:"
        );
        let _ = writeln!(
            out,
            "    %default = dyn.global_ref @{default}\n    dyn.store %result, %default"
        );
        flow.connect(Flow::Property(b"exports".to_vec()), Flow::Global(default));
        for (index, name) in names.iter().enumerate() {
            let global = modules::commonjs_named(id, index);
            let name_attr = mlir_str(name.as_bytes());
            let _ = writeln!(
                out,
                r#"    %key{index} = dyn.string {name_attr}
    %value{index} = dyn.object.own_export %result, %key{index}
    %slot{index} = dyn.global_ref @{global}
    %bad{index} = dyn.is_exception %value{index}
    cf.cond_br %bad{index}, ^named_error, ^save{index}
  ^save{index}:
    dyn.store %value{index}, %slot{index}"#
            );
            flow.connect(
                Flow::Property(name.as_bytes().into()),
                Flow::Global(global.clone()),
            );
            flow.connect(Flow::DynamicProperty, Flow::Global(global));
        }
        out.push_str("    %yes = dyn.bool true\n    dyn.store %yes, %seen\n    cf.br ^done\n  ^done:\n    %undefined = dyn.undefined\n    return %undefined : !dyn.value\n  ^error:\n    return %result : !dyn.value\n");
        if !names.is_empty() {
            out.push_str("  ^named_error:\n    %token = dyn.exception_token\n    return %token : !dyn.value\n");
            flow.seed(Flow::ModuleException(id), Fact::Error);
        }
        out.push_str("}\n");
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn new_object(&mut self) -> String {
        let value = self.op("dyn.object.new".into());
        self.flow.new_object(self.value_flow(&value));
        value
    }

    pub(super) fn define_data(&mut self, object: &str, property: &str, value: &str) {
        let key = self.string(property.as_bytes());
        self.record_property_write(object, &key, value);
        self.op(format!("dyn.object.define {object}, {key}, {value}, 0"));
    }

    pub(super) fn wrapper_get(&mut self, name: &str) -> String {
        let key = self.string(name.as_bytes());
        let value = self.op(format!("dyn.object.get %wrapper, {key}"));
        self.flow.connect(
            Flow::Property(name.as_bytes().into()),
            self.value_flow(&value),
        );
        value
    }

    pub(super) fn wrapper_set(&mut self, name: &str, value: &str) {
        let key = self.string(name.as_bytes());
        self.record_property_write("%wrapper", &key, value);
        self.op(format!("dyn.object.set %wrapper, {key}, {value}, 0"));
    }

    pub(super) fn commonjs_module_member(
        &mut self,
        object: &Expression<'_>,
        property: &str,
        span: Span,
    ) -> Result<Option<(String, String)>> {
        if !self.m.is_commonjs() {
            return Ok(None);
        }
        if let Expression::Identifier(id) = unwrap(object)
            && id.name == "module"
            && self.symbol(id).is_none()
        {
            if property != "exports" {
                return unsupported(span, &format!("CommonJS module.{property}"));
            }
            return Ok(Some((
                self.wrapper_get("module"),
                self.string(property.as_bytes()),
            )));
        }
        Ok(None)
    }
}
