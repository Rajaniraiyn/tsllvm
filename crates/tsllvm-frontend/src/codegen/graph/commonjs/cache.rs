//! The observable Node cache owns the records used by native CJS loading.

use super::*;

pub(super) fn emit_cache(out: &mut String, observable: bool) {
    out.push_str(concat!(dyn_op_name!(Global), " @cjs.cache\n"));
    FunctionBuilder::dyn_value("cjs.cache.get")
        .closed(true)
        .begin(out);
    out.push_str(concat!(
        r#"    %slot = "#,
        dyn_op_name!(GlobalRef),
        r#" @cjs.cache
    %old = "#,
        dyn_op_name!(Load),
        r#" %slot
    %exists = "#,
        dyn_op_name!(Truthy),
        r#" %old
    cf.cond_br %exists, ^done(%old : !dyn.value), ^create
  ^create:
    %cache = "#,
        dyn_op_name!(ObjectNew),
        r#"
    %key = "#,
        dyn_op_name!(String),
        r#" "__proto__"
    %null = "#,
        dyn_op_name!(Null),
        r#"
    %defined = "#,
        dyn_op_name!(ObjectDefine),
        r#" %cache, %key, %null, 1
    "#,
        dyn_op_name!(Store),
        r#" %cache, %slot
    cf.br ^done(%cache : !dyn.value)
  ^done(%value: !dyn.value):
    return %value : !dyn.value
"#
    ));
    FunctionBuilder::end(out, None);
    if observable {
        out.push_str(concat!(dyn_op_name!(Global), " @cjs.main\n"));
        FunctionBuilder::closure("cjs.require").begin(out);
        out.push_str(concat!(
            r#"    %module = "#,
            dyn_op_name!(Capture),
            r#" %self, 0 : !dyn.value
    %specifier = "#,
            dyn_op_name!(Arg),
            r#" %args, %argc, 0
    %key = "#,
            dyn_op_name!(String),
            r#" "require"
    %method = "#,
            dyn_op_name!(ObjectGet),
            r#" %module, %key
    %failed = "#,
            dyn_op_name!(IsException),
            r#" %method
    cf.cond_br %failed, ^error, ^invoke
  ^invoke:
    %result = "#,
            dyn_op_name!(Invoke),
            r#" %method, %module(%specifier) "mod.require"
    return %result : !dyn.value
  ^error:
    return %method : !dyn.value
"#
        ));
        FunctionBuilder::end(out, None);
    }
}

pub(super) fn emit_load(
    out: &mut String,
    linked: &crate::modules::Linked<'_>,
    preserve_exports: bool,
) {
    let id = linked.id;
    let graph = linked.graph;
    let commonjs = graph.is_commonjs(id);
    let observable = graph.commonjs_loader_observable();
    let prelinked = observable && commonjs && graph.json_source(id).is_none();
    let mixed_cycles = graph.has_mixed_require_cycles();
    let circular_exports = commonjs && graph.uses_commonjs_circular_exports();
    let filename = graph.filename(id).unwrap_or_default();
    let filename = mlir_str(filename.as_bytes());
    let parent = if id == 0 {
        dyn_op_name!(Null)
    } else {
        dyn_op_name!(Undefined)
    };
    if commonjs {
        let symbol = format!("mod{id}.load");
        let function = FunctionBuilder::dyn_value(&symbol).closed(true);
        function.begin(out);
        let _ = writeln!(
            out,
            "    %parent = {parent}
    %result = func.call @mod{id}.load_from(%parent) : (!dyn.value) -> !dyn.value"
        );
        function.return_value(out, "%result");
        FunctionBuilder::end(out, None);
    }
    if preserve_exports {
        let symbol = format!("mod{id}.load_snapshot");
        let function = FunctionBuilder::dyn_value(&symbol);
        function.begin(out);
        let _ = writeln!(
            out,
            "    %parent = {dyn_op_undefined}
    %snapshot = arith.constant true
    %result = func.call @mod{id}.activate(%parent, %snapshot) : (!dyn.value, i1) -> !dyn.value",
            dyn_op_undefined = crate::dyn_ops::DynOp::Undefined
        );
        function.return_value(out, "%result");
        FunctionBuilder::end(out, None);
    }
    let (begin, end) = if mixed_cycles {
        (
            concat!(
                "    %running = ",
                dyn_op_name!(Bool),
                " true\n    %entered = ",
                dyn_op_name!(CommonJSSetExecuting),
                " %module, %running\n"
            ),
            concat!(
                "    %stopped = ",
                dyn_op_name!(Bool),
                " false\n    %left = ",
                dyn_op_name!(CommonJSSetExecuting),
                " %module, %stopped\n"
            ),
        )
    } else {
        ("", "")
    };
    let check_bridge = !commonjs && graph.require_needs_cycle_check(id);
    let after_loaded = if check_bridge {
        "^check_bridge"
    } else if circular_exports {
        "^check_partial"
    } else {
        "^exports(%current : !dyn.value)"
    };
    let after_status = if prelinked {
        "^check_pending"
    } else {
        after_loaded
    };
    let pending = if prelinked {
        format!(
            r#"  ^check_pending:
    %alreadyLoaded = {dyn_op_truthy} %status
    cf.cond_br %alreadyLoaded, ^exports(%current : !dyn.value), ^take_pending
  ^take_pending:
    %pendingWrapper = {dyn_op_common_jstake_wrapper} %current
    %hasWrapper = {dyn_op_truthy} %pendingWrapper
    cf.cond_br %hasWrapper, ^evaluate(%pendingWrapper, %current : !dyn.value, !dyn.value), {after_loaded}
"#,
            dyn_op_truthy = crate::dyn_ops::DynOp::Truthy,
            dyn_op_common_jstake_wrapper = crate::dyn_ops::DynOp::CommonJSTakeWrapper
        )
    } else {
        String::new()
    };
    let link = if observable {
        concat!(
            "    %linked = ",
            dyn_op_name!(CommonJSChild),
            " %parent, %current, 1
    %linkFailed = ",
            dyn_op_name!(IsException),
            " %linked
    cf.cond_br %linkFailed, ^return_error(%linked : !dyn.value), ^cached_status"
        )
    } else {
        "    cf.br ^cached_status"
    };
    let cached = if observable || circular_exports {
        format!(
            r#"{link}
  ^cached_status:
    %statusKey = {dyn_op_string} "loaded"
    %status = {dyn_op_object_get} %current, %statusKey
    %statusFailed = {dyn_op_is_exception} %status
    cf.cond_br %statusFailed, ^return_error(%status : !dyn.value), {after_status}"#,
            dyn_op_string = crate::dyn_ops::DynOp::String,
            dyn_op_object_get = crate::dyn_ops::DynOp::ObjectGet,
            dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
        )
    } else {
        "    cf.br ^exports(%current : !dyn.value)".into()
    };
    let partial = if circular_exports {
        concat!(
            "  ^check_partial:
    %ready = ",
            dyn_op_name!(Truthy),
            " %status
    cf.cond_br %ready, ^exports(%current : !dyn.value), ^partial
  ^partial:
    %parts = ",
            dyn_op_name!(CommonJSPartialExports),
            " %current
    return %parts : !dyn.value\n"
        )
    } else {
        ""
    };
    let check_bridge = if check_bridge {
        format!(
            r#"  ^check_bridge:
    %ready = {dyn_op_truthy} %status
    cf.cond_br %ready, ^exports(%current : !dyn.value), ^cached_bridge
  ^cached_bridge:
    %runningBridge = {dyn_op_common_jsexecuting} %current
    %reentry = {dyn_op_truthy} %runningBridge
    cf.cond_br %reentry, ^check_reentry, ^exports(%current : !dyn.value)
  ^check_reentry:
    %cycle = func.call @mod{id}.check_esm_reentry(%parent) : (!dyn.value) -> !dyn.value
    %cycleFailed = {dyn_op_is_exception} %cycle
    cf.cond_br %cycleFailed, ^return_error(%cycle : !dyn.value), ^exports(%current : !dyn.value)
"#,
            dyn_op_truthy = crate::dyn_ops::DynOp::Truthy,
            dyn_op_common_jsexecuting = crate::dyn_ops::DynOp::CommonJSExecuting,
            dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
        )
    } else {
        String::new()
    };
    let cleanup = if observable {
        concat!(
            "    %unlinked = ",
            dyn_op_name!(CommonJSChild),
            " %parent, %module, 2
    %unlinkFailed = ",
            dyn_op_name!(IsException),
            " %unlinked
    cf.cond_br %unlinkFailed, ^return_error(%unlinked : !dyn.value), ^rethrow"
        )
    } else {
        "    cf.br ^rethrow"
    };
    let finish = if observable || preserve_exports || circular_exports {
        let record = if preserve_exports {
            concat!(
                "    %saved = ",
                dyn_op_name!(CommonJSSaveExports),
                " %module, %completed\n"
            )
        } else {
            ""
        };
        let next = if preserve_exports {
            "^read_load_result"
        } else {
            "^exports(%module : !dyn.value)"
        };
        let restore = if observable || circular_exports {
            format!(
                "    %restored = {dyn_op_common_jsrestore_exports} %module\n    %restoreFailed = {dyn_op_is_exception} %restored\n    cf.cond_br %restoreFailed, ^return_error(%restored : !dyn.value), {next}",
                dyn_op_common_jsrestore_exports = crate::dyn_ops::DynOp::CommonJSRestoreExports,
                dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
            )
        } else {
            format!("    cf.br {next}")
        };
        // The ESM translator snapshots the live return when it initiates the
        // load. An import of an already loaded record consumes the earlier
        // snapshot in the cached path below.
        let read_result = if preserve_exports {
            concat!(
                r#"
  ^read_load_result:
    %loadValue = "#,
                dyn_op_name!(ObjectGet),
                r#" %module, %exportKey
    %loadFailed = "#,
                dyn_op_name!(IsException),
                r#" %loadValue
    cf.cond_br %loadFailed, ^return_error(%loadValue : !dyn.value), ^choose_load_result
  ^choose_load_result:
    cf.cond_br %snapshot, ^snapshot_load_result, ^return_load_result
  ^snapshot_load_result:
    %remembered = "#,
                dyn_op_name!(CommonJSSaveExports),
                r#" %module, %loadValue
    cf.br ^exports(%module : !dyn.value)
  ^return_load_result:
    return %loadValue : !dyn.value"#
            )
        } else {
            ""
        };
        format!(
            r#"    cf.cond_br %updateFailed, ^evict, ^save
  ^save:
    %exportKey = {dyn_op_string} "exports"
    %completed = {dyn_op_object_get} %module, %exportKey
    %exportFailed = {dyn_op_is_exception} %completed
    cf.cond_br %exportFailed, ^evict, ^remember
  ^remember:
{record}{restore}{read_result}"#,
            dyn_op_string = crate::dyn_ops::DynOp::String,
            dyn_op_object_get = crate::dyn_ops::DynOp::ObjectGet,
            dyn_op_is_exception = crate::dyn_ops::DynOp::IsException
        )
    } else {
        "    cf.cond_br %updateFailed, ^evict, ^exports(%module : !dyn.value)".into()
    };
    let saved = if preserve_exports {
        concat!(
            "    cf.cond_br %snapshot, ^saved, ^get
  ^saved:
    %captured = ",
            dyn_op_name!(CommonJSTakeExports),
            " %record
    %absent = ",
            dyn_op_name!(Binary),
            " seq %captured, %undefined
    %read = ",
            dyn_op_name!(Truthy),
            " %absent
    cf.cond_br %read, ^get, ^return_saved
  ^return_saved:
    return %captured : !dyn.value
  ^get:\n"
        )
    } else {
        ""
    };
    let evaluate = if commonjs {
        format!(
            "func.call @mod{id}.eval(%wrapper, %initial) : (!dyn.value, !dyn.value) -> !dyn.value"
        )
    } else {
        format!(
            "func.call @mod{id}.require_esm(%wrapper, %parent) : (!dyn.value, !dyn.value) -> !dyn.value"
        )
    };
    let initial = if prelinked {
        concat!(
            r#"    %initial = "#,
            dyn_op_name!(ObjectGet),
            r#" %module, %key
    %readFailed = "#,
            dyn_op_name!(IsException),
            r#" %initial
    cf.cond_br %readFailed, ^evict, ^bind_exports
  ^bind_exports:
    %bound = "#,
            dyn_op_name!(ObjectSet),
            r#" %wrapper, %key, %initial, 1
    %bindFailed = "#,
            dyn_op_name!(IsException),
            r#" %bound
    cf.cond_br %bindFailed, ^evict, ^invoke
  ^invoke:
"#
        )
    } else {
        concat!(
            "    %initial = ",
            dyn_op_name!(ObjectGet),
            " %wrapper, %key\n"
        )
    };
    FunctionBuilder::dyn_value(&format!("mod{id}.load_from"))
        .arguments("%parent: !dyn.value")
        .closed(true)
        .write(
            out,
            &format!(
                "    %snapshot = arith.constant false
    %result = func.call @mod{id}.activate(%parent, %snapshot) : (!dyn.value, i1) -> !dyn.value
    return %result : !dyn.value
"
            ),
        );
    FunctionBuilder::dyn_value(&format!("mod{id}.activate"))
        .arguments("%parent: !dyn.value, %snapshot: i1")
        .closed(true)
        .begin(out);
    let _ = writeln!(
        out,
        r#"    %cache = func.call @cjs.cache.get() : () -> !dyn.value
    %filename = {dyn_op_string} {filename}
    %current = {dyn_op_object_get} %cache, %filename
    %lookupFailed = {dyn_op_is_exception} %current
    cf.cond_br %lookupFailed, ^return_error(%current : !dyn.value), ^check_cache
  ^check_cache:
    %undefined = {dyn_op_undefined}
    %missing = {dyn_op_binary} seq %current, %undefined
    %miss = {dyn_op_truthy} %missing
    cf.cond_br %miss, ^open, ^cached
  ^cached:
{cached}
{pending}{check_bridge}{partial}  ^open:
    %newWrapper = func.call @mod{id}.open(%parent) : (!dyn.value) -> !dyn.value
    %openFailed = {dyn_op_is_exception} %newWrapper
    cf.cond_br %openFailed, ^return_error(%newWrapper : !dyn.value), ^publish
  ^publish:
    %moduleKey = {dyn_op_string} "module"
    %newModule = {dyn_op_object_get} %newWrapper, %moduleKey
    %cached = {dyn_op_object_set} %cache, %filename, %newModule, 1
    %cacheFailed = {dyn_op_is_exception} %cached
    cf.cond_br %cacheFailed, ^return_error(%cached : !dyn.value), ^evaluate(%newWrapper, %newModule : !dyn.value, !dyn.value)
  ^evaluate(%wrapper: !dyn.value, %module: !dyn.value):
    %key = {dyn_op_string} "exports"
{initial}{begin}    %result = {evaluate}
{end}    %failed = {dyn_op_is_exception} %result
    cf.cond_br %failed, ^evict, ^finish
  ^finish:
    %loadedKey = {dyn_op_string} "loaded"
    %yes = {dyn_op_bool} true
    %updated = {dyn_op_object_set} %module, %loadedKey, %yes, 1
    %updateFailed = {dyn_op_is_exception} %updated
{finish}
  ^evict:
    %throwSite = {dyn_op_exception_site}
    %thrown = {dyn_op_take_exception}
    %deleted = {dyn_op_object_delete} %cache, %filename, 1
    %deleteFailed = {dyn_op_is_exception} %deleted
    cf.cond_br %deleteFailed, ^return_error(%deleted : !dyn.value), ^cleanup
  ^cleanup:
{cleanup}
  ^rethrow:
    {dyn_op_resume_raise} %thrown, %throwSite
    {dyn_op_return_exception}
  ^return_error(%exception: !dyn.value):
    return %exception : !dyn.value
  ^exports(%record: !dyn.value):
{saved}    %property = {dyn_op_string} "exports"
    %value = {dyn_op_object_get} %record, %property
    return %value : !dyn.value"#,
        dyn_op_string = crate::dyn_ops::DynOp::String,
        dyn_op_object_get = crate::dyn_ops::DynOp::ObjectGet,
        dyn_op_is_exception = crate::dyn_ops::DynOp::IsException,
        dyn_op_undefined = crate::dyn_ops::DynOp::Undefined,
        dyn_op_binary = crate::dyn_ops::DynOp::Binary,
        dyn_op_truthy = crate::dyn_ops::DynOp::Truthy,
        dyn_op_object_set = crate::dyn_ops::DynOp::ObjectSet,
        dyn_op_bool = crate::dyn_ops::DynOp::Bool,
        dyn_op_exception_site = crate::dyn_ops::DynOp::ExceptionSite,
        dyn_op_take_exception = crate::dyn_ops::DynOp::TakeException,
        dyn_op_object_delete = crate::dyn_ops::DynOp::ObjectDelete,
        dyn_op_resume_raise = crate::dyn_ops::DynOp::ResumeRaise,
        dyn_op_return_exception = crate::dyn_ops::DynOp::ReturnException
    );
    FunctionBuilder::end(out, None);
}
