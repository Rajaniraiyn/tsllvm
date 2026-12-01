#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define TIMER_FUNCTION(name, arity, entry) static tsv original_##name;
#include "tsllvm_intrinsics.def"
#undef TIMER_FUNCTION

static void install_async_constructors(tsv global) {
#define ASYNC_CONSTRUCTOR(name, arity, call, construct, init, holder)          \
  init();                                                                     \
  define(as_object(global), ascii(#name), holder, WRITABLE | CONFIGURABLE);
#include "tsllvm_intrinsics.def"
#undef ASYNC_CONSTRUCTOR
}

static void init_node_process(void);

// Included after the native host entries. Keep installation behind dispatcher
// startup so synchronous programs can discard the host and its entry points.
void tsllvm_rt_async_install(void) {
  tsv global = tsllvm_rt_realm_global();
  timeout_prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  immediate_prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  host_process = tsllvm_rt_object_new();
  emitter_initialize(host_process);
  install_async_constructors(global);

#define ASYNC_VALUE(name, value)                                               \
  define(as_object(global), ascii(#name), value, WRITABLE | CONFIGURABLE);
#define ASYNC_FUNCTION(name, arity, entry)                                     \
  define(as_object(global), ascii(#name), native(entry, #name, arity),         \
         DATA_PROPERTY);
#define TIMER_FUNCTION(name, arity, entry)                                     \
  original_##name = native(entry, #name, arity);                               \
  define(as_object(global), ascii(#name), original_##name, DATA_PROPERTY);
#define HOST_EXPORT(owner, name, arity, entry)                                 \
  define(as_object(owner), ascii(#name), native(entry, #name, arity),          \
         DATA_PROPERTY);
#define HOST_METHOD(owner, name, arity, entry)                                 \
  install_builtin_method(owner, #name, entry, arity);
#define HOST_SYMBOL_METHOD(owner, name, arity, entry)                          \
  define(as_object(owner), well_known_##name(),                                \
         native(entry, "[Symbol." #name "]", arity), WRITABLE | CONFIGURABLE);
#define HOST_ALIAS(owner, name, target)                                        \
  define(as_object(owner), ascii(#name), get_property(owner, ascii(#target)),  \
         WRITABLE | CONFIGURABLE);
#define HOST_ACCESSOR(owner, name, get, set)                                   \
  do {                                                                         \
    tsaccessor *accessor = heap_alloc_layout(sizeof *accessor, HEAP_ACCESSOR); \
    *accessor = (tsaccessor){native(get, "get " #name, 0),                     \
                             native(set, "set " #name, 1)};                    \
    define(as_object(owner), ascii(#name), (uintptr_t)accessor,                \
           ACCESSOR | CONFIGURABLE | ENUMERABLE);                              \
  } while (0);
#include "tsllvm_intrinsics.def"
#undef HOST_ACCESSOR
#undef HOST_EXPORT
#undef TIMER_FUNCTION
#undef HOST_ALIAS
#undef HOST_SYMBOL_METHOD
#undef HOST_METHOD
#undef ASYNC_FUNCTION
#undef ASYNC_CONSTRUCTOR
#undef ASYNC_VALUE

  init_node_process();
  watch_property(as_object(host_process), ascii("emit"), &process_emit_cell);
}

// The module starts with the original timer functions. Its properties and the
// global properties are independent after initialization.
static tsv load_node_timers(void) {
  tsv object = tsllvm_rt_object_new();
#define TIMER_FUNCTION(name, arity, entry)                                     \
  define(as_object(object), ascii(#name), original_##name, DATA_PROPERTY);
#include "tsllvm_intrinsics.def"
#undef TIMER_FUNCTION
  return object;
}

static tsv load_node_process(void) { return host_process; }

#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
