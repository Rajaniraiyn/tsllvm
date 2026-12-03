// The realm keeps these identities even if the corresponding property is
// replaced or deleted. Their storage is independent of the active JS frames.
#define CONSOLE(name, formatter, args, effects, specialization)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)

static void heap_mark_realm_tsv(tsheap_marker *marker, const void *storage,
                                size_t bytes) {
  const tsv *values = storage;
  for (size_t i = 0; i < bytes / sizeof *values; ++i)
    heap_mark_boxed(marker, values[i]);
}

static void heap_mark_realm_tsaccessor_ptr(tsheap_marker *marker,
                                           const void *storage, size_t bytes) {
  const tsaccessor_ptr *pairs = storage;
  for (size_t i = 0; i < bytes / sizeof *pairs; ++i)
    heap_mark_raw(marker, pairs[i]);
}

static void heap_mark_realm_tswatchpoint(tsheap_marker *marker,
                                         const void *storage, size_t bytes) {
  const tswatchpoint *points = storage;
  for (size_t i = 0; i < bytes / sizeof *points; ++i)
    heap_mark_raw(marker, points[i].key);
}

static void heap_mark_realm(tsheap_marker *marker, const tsrealm *realm,
                            const tsintrinsic *methods,
                            const tsarray_intrinsic *array_methods) {
#define REALM_FIELD(type, name, suffix)                                        \
  heap_mark_realm_##type(marker,                                               \
                         realm == &primary_realm ? &primary_##name             \
                                                 : &realm->state_##name,       \
                         sizeof primary_##name);
#include "../core/tsllvm_realm_state.def"
  if (methods)
    for (size_t i = 0; i < INTRINSIC_COUNT; ++i) {
      heap_mark_boxed(marker, methods[i].function);
      heap_mark_raw(marker, methods[i].slot.key);
    }
  if (array_methods)
    for (size_t i = 0; i < ARRAY_INTR_COUNT; ++i) {
      heap_mark_boxed(marker, array_methods[i].method.value);
      heap_mark_raw(marker, array_methods[i].lookup.key);
    }
  heap_mark_raw(marker, realm->state_intrinsics);
  heap_mark_raw(marker, realm->array_methods);
  for (const tsrealm_lexical *lexical = realm->lexicals; lexical;
       lexical = lexical->next) {
    heap_mark_raw(marker, lexical);
    heap_mark_raw(marker, lexical->name);
    heap_mark_boxed(marker, lexical->value);
  }
}

static void heap_mark_stdio_chunks(tsheap_marker *marker,
                                   const tsstdio_chunk *chunk) {
  for (; chunk; chunk = chunk->next) {
    heap_mark_external(marker, sizeof *chunk + chunk->length);
    heap_mark_boxed(marker, chunk->callback);
  }
}

static void heap_mark_static_roots(tsheap_marker *marker) {
  heap_mark_realm(marker, &primary_realm, primary_intrinsics,
                  primary_array_intrinsics);
  if (RT_LINKED(TSLLVM_LINK_REALMS))
    for (const tsrealm *realm = primary_realm.next; realm; realm = realm->next)
      heap_mark_realm(marker, realm, realm->state_intrinsics,
                      realm->array_methods);

  static const tsv *const host_slots[] = {
      &timeout_prototype,     &immediate_prototype,   &host_process,
      &ffi_library_proto,     &cjs_warning_prototype, &node_buffer_ctor,
      &node_buffer_proto,     &node_fast_buffer,      &node_buffer_global,
      &node_buffer_pool,      &node_perf_constructor, &node_perf_original,
      &node_perf_replacement,
#define TIMER_FUNCTION(name, arity, entry) &original_##name,
#include "../abi/tsllvm_intrinsics.def"
  };
  for (size_t i = 0; i < sizeof host_slots / sizeof *host_slots; ++i)
    heap_mark_boxed(marker, *host_slots[i]);
  heap_mark_raw(marker, node_perf_brand);
  for (size_t i = 0; i < sizeof node_stat_proto / sizeof *node_stat_proto; ++i)
    heap_mark_boxed(marker, node_stat_proto[i]);
  for (size_t i = 0; i < FS_DATE_COUNT; ++i)
    heap_mark_raw(marker, node_stat_dates[i]);
  heap_mark_boxed(marker, node_dirent_proto);
  heap_mark_boxed(marker, node_dirent_ctor);
  heap_mark_raw(marker, node_dirent_type);
  heap_mark_boxed(marker, process_exec_path);
  if (RT_LINKED(TSLLVM_LINK_HOST_JOBS))
    for (size_t i = 0; i < sizeof process_output / sizeof *process_output;
         ++i) {
      const tsstdio_output *output = &process_output[i];
      heap_mark_boxed(marker, output->stream);
      heap_mark_stdio_chunks(marker, output->first);
      heap_mark_stdio_chunks(marker, output->completed);
      heap_mark_stdio_chunks(marker, output->deferred);
    }
  heap_mark_raw(marker, process_emit_cell.key);
  heap_mark_boxed(marker, event_emitter_constructor);
  heap_mark_boxed(marker, event_emitter_proto);
  heap_mark_raw(marker, event_error_monitor);
  heap_mark_raw(marker, event_capture);
  heap_mark_boxed(marker, console_cycle_message);
  heap_mark_raw(marker, node_error_brand_symbol);
  for (const tscompiled_script *script = test262_scripts; script;
       script = script->next) {
    heap_mark_raw(marker, script);
    heap_mark_raw(marker, script->source);
  }
  for (size_t i = 0; i < module_record_count; ++i) {
    const tsesm *module = &module_records[i];
    heap_mark_boxed(marker, module->error);
    heap_mark_boxed(marker, module->require_origin);
    heap_mark_raw(marker, module->evaluation);
    heap_mark_raw(marker, module->body_promise);
  }
  heap_mark_raw(marker, module_entry_evaluation);
  heap_mark_raw(marker, symbol_registry);
  for (const console_count *count = console_counts; count; count = count->next)
    heap_mark_raw(marker, count->label);
  for (const count_warning *warning = warning_head; warning;
       warning = warning->next)
    heap_mark_raw(marker, warning->label);
}

static void heap_mark_builtin_module(tsheap_marker *marker,
                                     const tsbuiltin_module *module) {
  heap_mark_boxed(marker, module->object);
  heap_mark_boxed(marker, module->error);
  if (module->cells) {
    heap_mark_raw(marker, module->cells);
    for (size_t i = 0; i < module->count; ++i) {
      heap_mark_raw(marker, module->cells[i].key);
      heap_mark_boxed(marker, module->cells[i].value);
    }
  }
}

static void heap_mark_builtin_modules(tsheap_marker *marker) {
#define BUILTIN_MODULE(name, load, mode)                                       \
  heap_mark_builtin_module(marker, &builtin_module_##name);
#include "../abi/tsllvm_intrinsics.def"
}

#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSOLE
