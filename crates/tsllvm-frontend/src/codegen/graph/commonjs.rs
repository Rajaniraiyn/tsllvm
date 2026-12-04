//! Native CommonJS activations. The loader caches the module record and each
//! invocation of the wrapper owns a fresh environment and initial exports.

use super::*;
use crate::modules;
use crate::modules::RequireResolution;

mod cache;
mod interop;
mod json;
pub(super) mod prelink;
mod resolve;

pub(in crate::codegen) use crate::modules::commonjs::WRAPPER_NAMES as PARAMS;

pub(super) fn emit_module_prototype(
    out: &mut String,
    graph: &modules::Graph,
    order: &[modules::ModuleId],
    flow: &mut ErrorFlow,
) {
    if !order.iter().any(|&id| graph.is_commonjs(id)) {
        return;
    }
    let observable = graph.commonjs_loader_observable();
    cache::emit_cache(out, observable);
    if !observable {
        return;
    }
    resolve::emit(out, graph, order, flow);
    let method = flow.add_functions(std::iter::once(1));
    flow.seed(Flow::Property(b"require".to_vec()), Fact::Function(method));
    flow.seed(Flow::Exception(method, None), Fact::Error);
    let wrapper = flow.add_functions(std::iter::once(1));
    flow.seed(Flow::Global("cjs.require".into()), Fact::Function(wrapper));
    flow.connect(Flow::Result(method), Flow::Result(wrapper));
    flow.connect(
        Flow::Exception(method, None),
        Flow::Exception(wrapper, None),
    );
    out.push_str(concat!(dyn_op_name!(Global), " @cjs.prototype\n"));
    FunctionBuilder::dyn_value("cjs.prototype.get").begin(out);
    out.push_str(concat!(
        r#"    %slot = "#,
        dyn_op_name!(GlobalRef),
        r#" @cjs.prototype
    %old = "#,
        dyn_op_name!(Load),
        r#" %slot
    %exists = "#,
        dyn_op_name!(Truthy),
        r#" %old
    cf.cond_br %exists, ^done(%old : !dyn.value), ^create
  ^create:
    %prototype = "#,
        dyn_op_name!(ObjectNew),
        r#"
    %require = "#,
        dyn_op_name!(Closure),
        r#" @cjs.module.require, "", "function () { [native code] }", 1, true () : () -> !dyn.value
    %key = "#,
        dyn_op_name!(String),
        r#" "require"
    %defined = "#,
        dyn_op_name!(ObjectDefine),
        r#" %prototype, %key, %require, 0
    %with_parent = "#,
        dyn_op_name!(CommonJSInstallParent),
        r#" %prototype
    "#,
        dyn_op_name!(Store),
        r#" %prototype, %slot
    cf.br ^done(%prototype : !dyn.value)
  ^done(%value: !dyn.value):
    return %value : !dyn.value
"#
    ));
    FunctionBuilder::end(out, None);
    FunctionBuilder::closure("cjs.module.require").begin(out);
    out.push_str(concat!(
        r#"    %argument = "#,
        dyn_op_name!(Arg),
        r#" %args, %argc, 0
    %specifier = "#,
        dyn_op_name!(CommonJSValidate),
        r#" %argument
    %invalid = "#,
        dyn_op_name!(IsException),
        r#" %specifier
    cf.cond_br %invalid, ^invalid_argument, ^importer
  ^invalid_argument:
    return %specifier : !dyn.value
  ^importer:
    %key = "#,
        dyn_op_name!(String),
        r#" "filename"
    %filename = "#,
        dyn_op_name!(ObjectGet),
        r#" %receiver, %key
    %failed = "#,
        dyn_op_name!(IsException),
        r#" %filename
    cf.cond_br %failed, ^error, ^dispatch
  ^dispatch:
"#
    ));
    for &id in order {
        if !graph.is_commonjs(id) || graph.module_require_requests(id).next().is_none() {
            continue;
        }
        let filename = mlir_str(graph.filename(id).unwrap_or_default().as_bytes());
        let _ = writeln!(
            out,
            "    %file{id} = {dyn_op_string} {filename}
    %matches{id} = {dyn_op_binary} seq %filename, %file{id}
    %known{id} = {dyn_op_truthy} %matches{id}
    cf.cond_br %known{id}, ^require{id}, ^next{id}
  ^require{id}:
    %value{id} = func.call @mod{id}.require(%receiver, %specifier) : (!dyn.value, !dyn.value) -> !dyn.value
    return %value{id} : !dyn.value
  ^next{id}:", dyn_op_string = crate::dyn_ops::DynOp::String, dyn_op_binary = crate::dyn_ops::DynOp::Binary, dyn_op_truthy = crate::dyn_ops::DynOp::Truthy
        );
        flow.connect(
            Flow::Global(format!("mod{id}.require.result")),
            Flow::Result(method),
        );
        flow.connect(
            Flow::Global(format!("mod{id}.require.exception")),
            Flow::Exception(method, None),
        );
    }
    out.push_str(concat!(
        r#"    "#,
        dyn_op_name!(ThrowError),
        r#" EvalError, "require() specifier is outside the closed-world build"
    "#,
        dyn_op_name!(ReturnException),
        r#"
  ^error:
    return %filename : !dyn.value
"#
    ));
    FunctionBuilder::end(out, None);
}

impl Module<'_, '_> {
    pub(in crate::codegen) fn is_commonjs(&self) -> bool {
        self.linked.is_some_and(|m| m.graph.is_commonjs(m.id))
    }

    pub(super) fn emit_commonjs_loader(
        &self,
        out: &mut String,
        flow: &mut ErrorFlow,
    ) -> Result<()> {
        let linked = self.linked.expect("CommonJS graph");
        let id = linked.id;
        let default = default_name(id);

        self.emit_commonjs_record(out, flow);

        let mut loader = String::new();
        let preserve_exports = linked.graph.commonjs_needs_export_snapshot(id);
        cache::emit_load(&mut loader, linked, preserve_exports);
        if linked.graph.commonjs_loader_observable() {
            flow.seed(Flow::ModuleException(id), Fact::Error);
        }

        let names = linked.graph.cjs_names(id);
        let _ = writeln!(
            loader,
            "{dyn_op_global} @{default}\n{dyn_op_global} @mod{id}.imported\n{dyn_op_global} @mod{id}.import_failed\n{dyn_op_global} @mod{id}.import_error",
            dyn_op_global = crate::dyn_ops::DynOp::Global
        );
        for index in 0..names.len() {
            let _ = writeln!(
                loader,
                "{dyn_op_global} @{}",
                commonjs_named(id, index),
                dyn_op_global = crate::dyn_ops::DynOp::Global
            );
        }
        FunctionBuilder::dyn_value(&format!("mod{id}.import"))
            .closed(true)
            .begin(&mut loader);
        let _ = writeln!(
            loader,
            "    %seen = {dyn_op_global_ref} @mod{id}.imported\n    %failedSlot = {dyn_op_global_ref} @mod{id}.import_failed\n    %errorSlot = {dyn_op_global_ref} @mod{id}.import_error\n    %yes = {dyn_op_bool} true\n    %status = {dyn_op_load} %seen",
            dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef,
            dyn_op_bool = crate::dyn_ops::DynOp::Bool,
            dyn_op_load = crate::dyn_ops::DynOp::Load
        );
        loader.push_str(concat!(
            "    %done = ",
            dyn_op_name!(Truthy),
            " %status\n    cf.cond_br %done, ^cached, ^load\n  ^load:\n"
        ));
        if linked.graph.needs_commonjs_prelink(id) {
            prelink::emit_gate(&mut loader, id, "^error", "^linked");
        }
        let entry = if preserve_exports {
            "load_snapshot"
        } else {
            "load"
        };
        let _ = writeln!(
            loader,
            "    %result = func.call @mod{id}.{entry}() : () -> !dyn.value\n    %failed = {dyn_op_is_exception} %result\n    cf.cond_br %failed, ^error, ^save\n  ^save:",
            dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
        );
        let _ = writeln!(
            loader,
            "    %default = {dyn_op_global_ref} @{default}\n    {dyn_op_store} %result, %default",
            dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef,
            dyn_op_store = crate::dyn_ops::DynOp::Store
        );
        flow.connect(Flow::Property(b"exports".to_vec()), Flow::Global(default));
        for (index, name) in names.iter().enumerate() {
            let global = commonjs_named(id, index);
            let name_attr = mlir_str(name.as_bytes());
            let _ = writeln!(
                loader,
                r#"    %key{index} = {dyn_op_string} {name_attr}
    %value{index} = {dyn_op_object_own_export} %result, %key{index}
    %slot{index} = {dyn_op_global_ref} @{global}
    %bad{index} = {dyn_op_is_exception} %value{index}
    cf.cond_br %bad{index}, ^error, ^save{index}
  ^save{index}:
    {dyn_op_store} %value{index}, %slot{index}"#,
                dyn_op_string = crate::dyn_ops::DynOp::String,
                dyn_op_object_own_export = crate::dyn_ops::DynOp::ObjectOwnExport,
                dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef,
                dyn_op_is_exception = crate::dyn_ops::DynOp::IsException,
                dyn_op_store = crate::dyn_ops::DynOp::Store
            );
            flow.connect(
                Flow::Property(name.as_bytes().into()),
                Flow::Global(global.clone()),
            );
            flow.connect(Flow::DynamicProperty, Flow::Global(global));
        }
        loader.push_str(concat!(
            r#"    "#,
            dyn_op_name!(Store),
            r#" %yes, %seen
    cf.br ^done
  ^cached:
    %wasFailed = "#,
            dyn_op_name!(Load),
            r#" %failedSlot
    %hasError = "#,
            dyn_op_name!(Truthy),
            r#" %wasFailed
    cf.cond_br %hasError, ^rethrow, ^done
  ^done:
    %undefined = "#,
            dyn_op_name!(Undefined),
            r#"
    return %undefined : !dyn.value
  ^error:
    %thrown = "#,
            dyn_op_name!(TakeException),
            r#"
    "#,
            dyn_op_name!(Store),
            r#" %thrown, %errorSlot
    "#,
            dyn_op_name!(Store),
            r#" %yes, %failedSlot
    "#,
            dyn_op_name!(Store),
            r#" %yes, %seen
    cf.br ^rethrow
  ^rethrow:
    %savedError = "#,
            dyn_op_name!(Load),
            r#" %errorSlot
    "#,
            dyn_op_name!(Raise),
            r#" %savedError
    "#,
            dyn_op_name!(ReturnException),
            r#"
"#
        ));
        if !names.is_empty() {
            flow.seed(Flow::ModuleException(id), Fact::Error);
        }
        FunctionBuilder::end(&mut loader, None);
        Location::Named("CommonJS module loader").template(out, &loader);
        self.emit_module_require(out, flow)
    }

    pub(super) fn emit_commonjs_record(&self, out: &mut String, flow: &mut ErrorFlow) {
        let linked = self.linked.expect("native module record");
        let id = linked.id;
        let mut open = FnGen::new(self, 0, flow);
        // This helper is a separate activation from the JS wrapper and init.
        open.body_id = self.function_base + self.fns.len() + 1;
        let wrapper = open.new_object();
        let module = open.new_object();
        let exports = open.new_object();
        let observable = linked.graph.commonjs_loader_observable();
        if observable {
            let prototype = open.op("func.call @cjs.prototype.get() : () -> !dyn.value".into());
            let key = open.string(b"__proto__");
            open.op(format!(
                "{dyn_op_object_define} {module}, {key}, {prototype}, 1",
                dyn_op_object_define = crate::dyn_ops::DynOp::ObjectDefine
            ));
        }
        let filename = linked.graph.filename(id).unwrap_or_default();
        let dirname = linked.graph.dirname(id).unwrap_or_default();
        let dir = open.string(dirname.as_bytes());
        let file = open.string(filename.as_bytes());
        if observable {
            open.define_commonjs_metadata(id == 0 && self.is_commonjs(), &module, &file, &dir);
        }
        open.define_data(&module, "exports", &exports);
        if observable {
            open.checked_object_op(format!(
                "{dyn_op_common_jschild} %parent, {module}, 0",
                dyn_op_common_jschild = crate::dyn_ops::DynOp::CommonJSChild
            ));
        }
        open.define_data(&module, "filename", &file);
        let unloaded = open.op(concat!(dyn_op_name!(Bool), " false").into());
        open.define_data(&module, "loaded", &unloaded);
        if observable {
            let children = open.op(dyn_op_name!(ArrayNew).into());
            open.define_data(&module, "children", &children);
            let paths = open.commonjs_paths(dirname);
            open.define_data(&module, "paths", &paths);
        }
        if observable && self.is_commonjs() {
            let source = mlir_str(b"function require(path) {\n    return mod.require(path);\n  }");
            let require = open.op(format!(
                "{dyn_op_closure} @cjs.require, \"require\", {source}, 1, true ({module}) : (!dyn.value) -> !dyn.value", dyn_op_closure = crate::dyn_ops::DynOp::Closure
            ));
            open.flow.connect(
                Flow::Global("cjs.require".into()),
                open.value_flow(&require),
            );
            let resolve = open.op(format!(
                "{dyn_op_closure} @cjs.resolve, \"resolve\", \"function resolve() {{ [native code] }}\", 2, true ({module}) : (!dyn.value) -> !dyn.value", dyn_op_closure = crate::dyn_ops::DynOp::Closure
            ));
            open.flow.connect(
                Flow::Global("cjs.resolve".into()),
                open.value_flow(&resolve),
            );
            open.define_data(&require, "resolve", &resolve);
            let cache = open.op("func.call @cjs.cache.get() : () -> !dyn.value".into());
            let main = open.op(concat!(dyn_op_name!(GlobalRef), " @cjs.main").into());
            let main = open.op(format!(
                "{dyn_op_load} {main}",
                dyn_op_load = crate::dyn_ops::DynOp::Load
            ));
            open.define_data(&require, "main", &main);
            open.define_data(&require, "cache", &cache);
            open.define_data(&wrapper, "require", &require);
        }
        open.define_data(&wrapper, "module", &module);
        open.define_data(&wrapper, "exports", &exports);
        open.define_data(&wrapper, "__filename", &file);
        open.define_data(&wrapper, "__dirname", &dir);
        open.term(format!("return {wrapper} : !dyn.value"));
        open.emit_exception_exit();
        FunctionBuilder::dyn_value(&format!("mod{id}.open"))
            .arguments("%parent: !dyn.value")
            .closed(true)
            .write(out, &open.body);
    }

    fn emit_module_require(&self, out: &mut String, flow: &mut ErrorFlow) -> Result<()> {
        let linked = self.linked.expect("CommonJS graph");
        let id = linked.id;
        let mut requests = linked.graph.module_require_requests(id).peekable();
        if requests.peek().is_none() {
            return Ok(());
        }
        let mut require = FnGen::new(self, 0, flow);
        require.body_id = require.flow.add_functions(std::iter::once(1));
        let mut emitted = std::collections::HashSet::new();
        for (specifier, target, span) in requests {
            if !emitted.insert(specifier) {
                continue;
            }
            let known = require.block();
            let next = require.block();
            let name = require.string(specifier.as_bytes());
            let same = require.binary(BinOp::StrictEquality, "%specifier", &name);
            let same = require.truthy(&same);
            require.term(format!("cf.cond_br {same}, {known}, {next}"));
            require.start(&known);
            let value = match target {
                RequireResolution::Found(target)
                    if linked.graph.builtin(*target) && !specifier.starts_with("node:") =>
                {
                    require.require_bare_builtin(*target, span)?
                }
                RequireResolution::Found(target) => {
                    require.require_value(*target, span, true, Some("%parent"))?
                }
                RequireResolution::Missing => {
                    require
                        .op(concat!(dyn_op_name!(CommonJSMissing), " %parent, %specifier").into())
                }
                RequireResolution::PackageError { code, message } => {
                    let code = require.string(code.as_bytes());
                    let message = require.string(message.as_bytes());
                    require.op(format!(
                        "{dyn_op_common_jspackage_error} {code}, {message}",
                        dyn_op_common_jspackage_error = crate::dyn_ops::DynOp::CommonJSPackageError
                    ))
                }
            };
            require.flow.connect(
                require.value_flow(&value),
                Flow::Global(format!("mod{id}.require.result")),
            );
            require.term(format!("return {value} : !dyn.value"));
            require.start(&next);
        }
        require.throw_error(
            "EvalError",
            "require() specifier is outside the closed-world build",
        );
        require.emit_exception_exit();
        require.flow.connect(
            Flow::Exception(require.body_id, None),
            Flow::Global(format!("mod{id}.require.exception")),
        );
        FunctionBuilder::dyn_value(&format!("mod{id}.require"))
            .arguments("%parent: !dyn.value, %specifier: !dyn.value")
            .write(out, &require.body);
        Ok(())
    }
}

impl FnGen<'_, '_, '_> {
    fn require_bare_builtin(&mut self, target: usize, span: Span) -> Result<String> {
        let cache = self.op("func.call @cjs.cache.get() : () -> !dyn.value".into());
        let record = self.object_get(&cache, "%specifier", span);
        let undefined = self.undefined();
        let missing = self.binary(BinOp::StrictEquality, &record, &undefined);
        let missing = self.truthy(&missing);
        let builtin = self.block();
        let cached = self.block();
        let result = self.block();
        self.term(format!("cf.cond_br {missing}, {builtin}, {cached}"));
        self.start(&cached);
        self.checked_object_op(format!(
            "{dyn_op_common_jschild} %parent, {record}, 1",
            dyn_op_common_jschild = crate::dyn_ops::DynOp::CommonJSChild
        ));
        let loaded = self.string(b"loaded");
        let loaded = self.object_get(&record, &loaded, span);
        let loaded = self.truthy(&loaded);
        let ready = self.block();
        let partial = self.block();
        self.term(format!("cf.cond_br {loaded}, {ready}, {partial}"));
        self.start(&partial);
        let partial = self.op(format!(
            "{dyn_op_common_jspartial_exports} {record}",
            dyn_op_common_jspartial_exports = crate::dyn_ops::DynOp::CommonJSPartialExports
        ));
        self.check_builtin_exception(&partial);
        self.term(format!("cf.br {result}({partial} : !dyn.value)"));

        self.start(&ready);
        let exports = self.string(b"exports");
        let value = self.object_get(&record, &exports, span);
        self.term(format!("cf.br {result}({value} : !dyn.value)"));

        self.start(&builtin);
        let original = self.require_value(target, span, true, None)?;
        self.term(format!("cf.br {result}({original} : !dyn.value)"));
        let merged = self.start_with_arg(&result);
        for source in [&value, &original, &partial] {
            self.flow
                .connect(self.value_flow(source), self.value_flow(&merged));
        }
        Ok(merged)
    }

    fn commonjs_paths(&mut self, dirname: &str) -> String {
        let paths = self.op(dyn_op_name!(ArrayNew).into());
        for directory in std::path::Path::new(dirname).ancestors() {
            if directory
                .file_name()
                .is_some_and(|name| name == "node_modules")
            {
                continue;
            }
            let path = directory.join("node_modules");
            let value = self.string(path.to_string_lossy().as_bytes());
            self.op(format!(
                "{dyn_op_array_append} {paths}, {value}",
                dyn_op_array_append = crate::dyn_ops::DynOp::ArrayAppend
            ));
        }
        paths
    }

    fn define_commonjs_metadata(&mut self, entry: bool, module: &str, file: &str, dir: &str) {
        let module_id = if entry {
            let main = self.op(concat!(dyn_op_name!(GlobalRef), " @cjs.main").into());
            let current = self.op(format!(
                "{dyn_op_load} {main}",
                dyn_op_load = crate::dyn_ops::DynOp::Load
            ));
            let known = self.truthy(&current);
            let first = self.block();
            let done = self.block();
            self.term(format!(
                "cf.cond_br {known}, {done}({file} : !dyn.value), {first}"
            ));
            self.start(&first);
            self.line(format!(
                "{dyn_op_store} {module}, {main}",
                dyn_op_store = crate::dyn_ops::DynOp::Store
            ));
            let dot = self.string(b".");
            self.term(format!("cf.br {done}({dot} : !dyn.value)"));
            self.start_with_arg(&done)
        } else {
            file.into()
        };
        self.define_data(module, "id", &module_id);
        self.define_data(module, "path", dir);
    }

    pub(super) fn new_object(&mut self) -> String {
        let value = self.op(dyn_op_name!(ObjectNew).into());
        self.flow.new_object(self.value_flow(&value));
        value
    }

    pub(super) fn define_data(&mut self, object: &str, property: &str, value: &str) {
        let key = self.string(property.as_bytes());
        self.record_property_write(object, &key, value);
        self.op(format!(
            "{dyn_op_object_define} {object}, {key}, {value}, 0",
            dyn_op_object_define = crate::dyn_ops::DynOp::ObjectDefine
        ));
    }

    pub(in crate::codegen) fn wrapper_get(&mut self, name: &str) -> String {
        let key = self.string(name.as_bytes());
        let value = self.op(format!(
            "{dyn_op_object_get} %wrapper, {key}",
            dyn_op_object_get = crate::dyn_ops::DynOp::ObjectGet
        ));
        self.flow.connect(
            Flow::Property(name.as_bytes().into()),
            self.value_flow(&value),
        );
        value
    }

    pub(in crate::codegen) fn wrapper_set(&mut self, name: &str, value: &str) {
        let key = self.string(name.as_bytes());
        self.record_property_write("%wrapper", &key, value);
        self.op(format!(
            "{dyn_op_object_set} %wrapper, {key}, {value}, 0",
            dyn_op_object_set = crate::dyn_ops::DynOp::ObjectSet
        ));
    }
}
