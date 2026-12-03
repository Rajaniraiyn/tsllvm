// Node v26.13.1 process entry frames. These describe Node's JS loader
// rather than the native launcher's implementation.
#define STACK_U32(value)                                                       \
  (uint8_t)(value), (uint8_t)((value) >> 8), (uint8_t)((value) >> 16),         \
      (uint8_t)((value) >> 24)
#define NODE_FRAME_METADATA(id, name, path, line, column, flags, position,     \
                            enclosing_line, enclosing_column)                  \
  static const struct {                                                        \
    uint8_t fields[TSLLVM_STACK_NAME];                                         \
    const char text[sizeof(name path)];                                        \
  } id = {{STACK_U32(sizeof(name) - 1), STACK_U32(line), STACK_U32(column),    \
           STACK_U32(flags), STACK_U32(position), STACK_U32(enclosing_line),   \
           STACK_U32(enclosing_column)},                                       \
          name path}
#define NODE_FRAME_AT(id, name, path, line, column, flags, position)           \
  NODE_FRAME_METADATA(id, name, path, line, column, flags, position, 0, 0)
#define NODE_FRAME(id, name, path, line, column, flags)                        \
  NODE_FRAME_AT(id, name, path, line, column, flags, UINT32_MAX)

#define CJS_LOADER "node:internal/modules/cjs/loader"
NODE_FRAME_METADATA(node_module_compile, "", CJS_LOADER, 1968, 14, 0, 67141,
                    1919, 29);
NODE_FRAME_METADATA(node_load_js, "", CJS_LOADER, 2108, 10, 0, 72806, 2064, 29);
NODE_FRAME_METADATA(node_module_load, "", CJS_LOADER, 1690, 32, 0, 56509, 1675,
                    25);
NODE_FRAME_METADATA(node_module_internal_load, "", CJS_LOADER, 1480, 12, 0,
                    49589, 1341, 16);
NODE_FRAME_METADATA(node_wrap_module_load, "wrapModuleLoad", CJS_LOADER, 261,
                    19, 0, 7322, 244, 1);
#undef CJS_LOADER
NODE_FRAME_METADATA(node_run_main, "executeUserEntryPoint",
                    "node:internal/modules/run_main", 171, 5, 0, 6817, 144, 1);
NODE_FRAME_METADATA(node_run_main_module, "",
                    "node:internal/main/run_main_module", 33, 47, 0, 1212, 1,
                    1);
NODE_FRAME_METADATA(node_module_job, "run",
                    "node:internal/modules/esm/module_job", 569, 25, 0, 21668,
                    558, 3);
NODE_FRAME_METADATA(node_esm_loader, "", "node:internal/modules/esm/loader",
                    650, 26, TSLLVM_STACK_ASYNC, 25756, 635, 34);
NODE_FRAME_METADATA(node_run_main_esm, "asyncRunEntryPointWithESMLoader",
                    "node:internal/modules/run_main", 105, 5,
                    TSLLVM_STACK_ASYNC, 3754, 90, 1);

NODE_FRAME(node_promise_all, "all", "", 0, 0,
           TSLLVM_STACK_ASYNC | TSLLVM_STACK_COMBINATOR |
               TSLLVM_STACK_PROMISE_ALL);
NODE_FRAME(node_promise_any, "any", "", 0, 0,
           TSLLVM_STACK_ASYNC | TSLLVM_STACK_COMBINATOR);
NODE_FRAME(node_promise_all_settled, "allSettled", "", 0, 0,
           TSLLVM_STACK_ASYNC | TSLLVM_STACK_COMBINATOR);
NODE_FRAME_AT(node_generator_next, "next", "", 0, 0, 0, 0);
NODE_FRAME_AT(node_generator_throw, "throw", "", 0, 0, 0, 0);
NODE_FRAME_AT(node_generator_return, "return", "", 0, 0, 0, 0);
NODE_FRAME(node_list_timeout, "listOnTimeout", "node:internal/timers", 685, 17,
           0);
NODE_FRAME(node_process_timers, "processTimers", "node:internal/timers", 618, 7,
           0);
NODE_FRAME(node_process_immediate, "processImmediate", "node:internal/timers",
           574, 21, 0);
NODE_FRAME(node_process_ticks, "processTicksAndRejections",
           "node:internal/process/task_queues", 85, 11, 0);

#undef NODE_FRAME
#undef NODE_FRAME_AT
#undef NODE_FRAME_METADATA
#undef STACK_U32

static const uint8_t *const node_cjs_entry_frames[] = {
    (const uint8_t *)&node_module_compile,
    (const uint8_t *)&node_load_js,
    (const uint8_t *)&node_module_load,
    (const uint8_t *)&node_module_internal_load,
    (const uint8_t *)&node_wrap_module_load,
    (const uint8_t *)&node_run_main,
    (const uint8_t *)&node_run_main_module,
    NULL,
};

static const uint8_t *const node_esm_entry_frames[] = {
    (const uint8_t *)&node_module_job,
    (const uint8_t *)&node_esm_loader,
    (const uint8_t *)&node_run_main_esm,
    NULL,
};

static const uint8_t *const node_timer_tail[] = {
    (const uint8_t *)&node_process_timers,
    NULL,
};

static const struct {
  const void *site;
  const char *type;
  const char *method;
} node_loader_methods[] = {
    {&node_module_compile, "Module", "_compile"},
    {&node_load_js, "Object", ".js"},
    {&node_module_load, "Module", "load"},
    {&node_module_internal_load, "Module", "_load"},
    {&node_run_main, "Module", "runMain"},
    {&node_module_job, "ModuleJob", "run"},
};

static const uint8_t *const *node_entry_frames(const uint8_t *site) {
  if (site == (const uint8_t *)&node_list_timeout)
    return node_timer_tail;
  uint32_t flags = tsllvm_source_read_u32(site + TSLLVM_STACK_FLAGS);
  if (flags & TSLLVM_STACK_COMMONJS_ENTRY)
    return node_cjs_entry_frames;
  if (flags & TSLLVM_STACK_ESM_ENTRY)
    return node_esm_entry_frames;
  return NULL;
}
