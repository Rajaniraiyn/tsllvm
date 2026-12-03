//! The observable Node cache owns the records used by native CJS loading.

use super::*;

pub(super) fn emit_cache(out: &mut String, observable: bool) {
    out.push_str("dyn.global @cjs.cache\n");
    FunctionBuilder::dyn_value("cjs.cache.get").begin(out);
    out.push_str(
        r#"    %slot = dyn.global_ref @cjs.cache
    %old = dyn.load %slot
    %exists = dyn.truthy %old
    cf.cond_br %exists, ^done(%old : !dyn.value), ^create
  ^create:
    %cache = dyn.object.new
    %key = dyn.string "__proto__"
    %null = dyn.null
    %defined = dyn.object.define %cache, %key, %null, 1
    dyn.store %cache, %slot
    cf.br ^done(%cache : !dyn.value)
  ^done(%value: !dyn.value):
    return %value : !dyn.value
"#,
    );
    FunctionBuilder::end(out, None);
    if observable {
        out.push_str("dyn.global @cjs.main\n");
        FunctionBuilder::closure("cjs.require").begin(out);
        out.push_str(
            r#"    %module = dyn.capture %self, 0 : !dyn.value
    %specifier = dyn.arg %args, %argc, 0
    %key = dyn.string "require"
    %method = dyn.object.get %module, %key
    %failed = dyn.is_exception %method
    cf.cond_br %failed, ^error, ^invoke
  ^invoke:
    %result = dyn.invoke %method, %module(%specifier) "mod.require"
    return %result : !dyn.value
  ^error:
    return %method : !dyn.value
"#,
        );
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
    let parent = if id == 0 { "dyn.null" } else { "dyn.undefined" };
    if commonjs {
        let symbol = format!("mod{id}.load");
        let function = FunctionBuilder::dyn_value(&symbol);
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
            "    %parent = dyn.undefined
    %snapshot = arith.constant true
    %result = func.call @mod{id}.activate(%parent, %snapshot) : (!dyn.value, i1) -> !dyn.value"
        );
        function.return_value(out, "%result");
        FunctionBuilder::end(out, None);
    }
    let (begin, end) = if mixed_cycles {
        (
            "    %running = dyn.bool true\n    %entered = dyn.cjs.set_executing %module, %running\n",
            "    %stopped = dyn.bool false\n    %left = dyn.cjs.set_executing %module, %stopped\n",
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
    %alreadyLoaded = dyn.truthy %status
    cf.cond_br %alreadyLoaded, ^exports(%current : !dyn.value), ^take_pending
  ^take_pending:
    %pendingWrapper = dyn.cjs.take_wrapper %current
    %hasWrapper = dyn.truthy %pendingWrapper
    cf.cond_br %hasWrapper, ^evaluate(%pendingWrapper, %current : !dyn.value, !dyn.value), {after_loaded}
"#,
        )
    } else {
        String::new()
    };
    let link = if observable {
        "    %linked = dyn.cjs.child %parent, %current, 1
    %linkFailed = dyn.is_exception %linked
    cf.cond_br %linkFailed, ^return_error(%linked : !dyn.value), ^cached_status"
    } else {
        "    cf.br ^cached_status"
    };
    let cached = if observable || circular_exports {
        format!(
            r#"{link}
  ^cached_status:
    %statusKey = dyn.string "loaded"
    %status = dyn.object.get %current, %statusKey
    %statusFailed = dyn.is_exception %status
    cf.cond_br %statusFailed, ^return_error(%status : !dyn.value), {after_status}"#
        )
    } else {
        "    cf.br ^exports(%current : !dyn.value)".into()
    };
    let partial = if circular_exports {
        "  ^check_partial:
    %ready = dyn.truthy %status
    cf.cond_br %ready, ^exports(%current : !dyn.value), ^partial
  ^partial:
    %parts = dyn.cjs.partial_exports %current
    return %parts : !dyn.value\n"
    } else {
        ""
    };
    let check_bridge = if check_bridge {
        format!(
            r#"  ^check_bridge:
    %ready = dyn.truthy %status
    cf.cond_br %ready, ^exports(%current : !dyn.value), ^cached_bridge
  ^cached_bridge:
    %runningBridge = dyn.cjs.executing %current
    %reentry = dyn.truthy %runningBridge
    cf.cond_br %reentry, ^check_reentry, ^exports(%current : !dyn.value)
  ^check_reentry:
    %cycle = func.call @mod{id}.check_esm_reentry(%parent) : (!dyn.value) -> !dyn.value
    %cycleFailed = dyn.is_exception %cycle
    cf.cond_br %cycleFailed, ^return_error(%cycle : !dyn.value), ^exports(%current : !dyn.value)
"#
        )
    } else {
        String::new()
    };
    let cleanup = if observable {
        "    %unlinked = dyn.cjs.child %parent, %module, 2
    %unlinkFailed = dyn.is_exception %unlinked
    cf.cond_br %unlinkFailed, ^return_error(%unlinked : !dyn.value), ^rethrow"
    } else {
        "    cf.br ^rethrow"
    };
    let finish = if observable || preserve_exports || circular_exports {
        let record = if preserve_exports {
            "    %saved = dyn.cjs.save_exports %module, %completed\n"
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
                "    %restored = dyn.cjs.restore_exports %module\n    %restoreFailed = dyn.is_exception %restored\n    cf.cond_br %restoreFailed, ^return_error(%restored : !dyn.value), {next}"
            )
        } else {
            format!("    cf.br {next}")
        };
        // The ESM translator snapshots the live return when it initiates the
        // load. An import of an already loaded record consumes the earlier
        // snapshot in the cached path below.
        let read_result = if preserve_exports {
            r#"
  ^read_load_result:
    %loadValue = dyn.object.get %module, %exportKey
    %loadFailed = dyn.is_exception %loadValue
    cf.cond_br %loadFailed, ^return_error(%loadValue : !dyn.value), ^choose_load_result
  ^choose_load_result:
    cf.cond_br %snapshot, ^snapshot_load_result, ^return_load_result
  ^snapshot_load_result:
    %remembered = dyn.cjs.save_exports %module, %loadValue
    cf.br ^exports(%module : !dyn.value)
  ^return_load_result:
    return %loadValue : !dyn.value"#
        } else {
            ""
        };
        format!(
            r#"    cf.cond_br %updateFailed, ^evict, ^save
  ^save:
    %exportKey = dyn.string "exports"
    %completed = dyn.object.get %module, %exportKey
    %exportFailed = dyn.is_exception %completed
    cf.cond_br %exportFailed, ^evict, ^remember
  ^remember:
{record}{restore}{read_result}"#
        )
    } else {
        "    cf.cond_br %updateFailed, ^evict, ^exports(%module : !dyn.value)".into()
    };
    let saved = if preserve_exports {
        "    cf.cond_br %snapshot, ^saved, ^get
  ^saved:
    %captured = dyn.cjs.take_exports %record
    %absent = dyn.binary seq %captured, %undefined
    %read = dyn.truthy %absent
    cf.cond_br %read, ^get, ^return_saved
  ^return_saved:
    return %captured : !dyn.value
  ^get:\n"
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
        r#"    %initial = dyn.object.get %module, %key
    %readFailed = dyn.is_exception %initial
    cf.cond_br %readFailed, ^evict, ^bind_exports
  ^bind_exports:
    %bound = dyn.object.set %wrapper, %key, %initial, 1
    %bindFailed = dyn.is_exception %bound
    cf.cond_br %bindFailed, ^evict, ^invoke
  ^invoke:
"#
    } else {
        "    %initial = dyn.object.get %wrapper, %key\n"
    };
    FunctionBuilder::dyn_value(&format!("mod{id}.load_from"))
        .arguments("%parent: !dyn.value")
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
        .begin(out);
    let _ = writeln!(
        out,
        r#"    %cache = func.call @cjs.cache.get() : () -> !dyn.value
    %filename = dyn.string {filename}
    %current = dyn.object.get %cache, %filename
    %lookupFailed = dyn.is_exception %current
    cf.cond_br %lookupFailed, ^return_error(%current : !dyn.value), ^check_cache
  ^check_cache:
    %undefined = dyn.undefined
    %missing = dyn.binary seq %current, %undefined
    %miss = dyn.truthy %missing
    cf.cond_br %miss, ^open, ^cached
  ^cached:
{cached}
{pending}{check_bridge}{partial}  ^open:
    %newWrapper = func.call @mod{id}.open(%parent) : (!dyn.value) -> !dyn.value
    %openFailed = dyn.is_exception %newWrapper
    cf.cond_br %openFailed, ^return_error(%newWrapper : !dyn.value), ^publish
  ^publish:
    %moduleKey = dyn.string "module"
    %newModule = dyn.object.get %newWrapper, %moduleKey
    %cached = dyn.object.set %cache, %filename, %newModule, 1
    %cacheFailed = dyn.is_exception %cached
    cf.cond_br %cacheFailed, ^return_error(%cached : !dyn.value), ^evaluate(%newWrapper, %newModule : !dyn.value, !dyn.value)
  ^evaluate(%wrapper: !dyn.value, %module: !dyn.value):
    %key = dyn.string "exports"
{initial}{begin}    %result = {evaluate}
{end}    %failed = dyn.is_exception %result
    cf.cond_br %failed, ^evict, ^finish
  ^finish:
    %loadedKey = dyn.string "loaded"
    %yes = dyn.bool true
    %updated = dyn.object.set %module, %loadedKey, %yes, 1
    %updateFailed = dyn.is_exception %updated
{finish}
  ^evict:
    %throwSite = dyn.exception_site
    %thrown = dyn.take_exception
    %deleted = dyn.object.delete %cache, %filename, 1
    %deleteFailed = dyn.is_exception %deleted
    cf.cond_br %deleteFailed, ^return_error(%deleted : !dyn.value), ^cleanup
  ^cleanup:
{cleanup}
  ^rethrow:
    dyn.resume_raise %thrown, %throwSite
    dyn.return_exception
  ^return_error(%exception: !dyn.value):
    return %exception : !dyn.value
  ^exports(%record: !dyn.value):
{saved}    %property = dyn.string "exports"
    %value = dyn.object.get %record, %property
    return %value : !dyn.value"#,
    );
    FunctionBuilder::end(out, None);
}
