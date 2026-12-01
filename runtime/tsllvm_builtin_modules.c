// Built-in ESM facades keep boxed export cells alongside their CommonJS
// identity. Only facades reached by the loader participate in synchronization.
#include "tsllvm_builtin_module_ids.h"

typedef struct {
  tsstr *key;
  tsv value;
} tsbuiltin_export;

typedef struct tsbuiltin_module {
  struct tsbuiltin_module *next;
  unsigned id;
  tsv object;
  const char *const *names;
  size_t count;
  tsbuiltin_export *cells;
  bool failed;
  tsv error;
} tsbuiltin_module;

static tsbuiltin_module *linked_builtins;

static tsv refresh_builtin_exports(tsbuiltin_module *module) {
  tsobject *object = as_object(module->object);
  for (size_t i = 0; i < module->count; ++i) {
    uint64_t index = own_slot(object, module->cells[i].key);
    tsv value = index == MISSING_SLOT ? TSV_UNDEFINED
                                      : get_own(object, index, module->object);
    if (value == TSV_EXCEPTION)
      return value;
    module->cells[i].value = value;
  }
  return TSV_UNDEFINED;
}

static tsv link_builtin_exports(tsbuiltin_module *module) {
  if (module->failed) {
    tsllvm_rt_raise(module->error);
    return TSV_EXCEPTION;
  }
  if (module->cells)
    return TSV_UNDEFINED;
  module->cells =
      heap_alloc_layout(module->count * sizeof *module->cells, HEAP_LEAF);
  memset(module->cells, 0, module->count * sizeof *module->cells);
  for (size_t i = 0; i < module->count; ++i)
    module->cells[i] =
        (tsbuiltin_export){ascii(module->names[i]), TSV_UNDEFINED};
  tsbuiltin_module **position = &linked_builtins;
  while (*position && (*position)->id < module->id)
    position = &(*position)->next;
  module->next = *position;
  *position = module;
  if (refresh_builtin_exports(module) == TSV_EXCEPTION) {
    module->error = tsllvm_rt_take_exception();
    module->failed = true;
    tsllvm_rt_raise(module->error);
    return TSV_EXCEPTION;
  }
  return TSV_UNDEFINED;
}

static tsv sync_builtin_esm_exports(tsv self, tsv receiver, const tsv *args,
                                    uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)count;
  for (tsbuiltin_module *module = linked_builtins; module;
       module = module->next)
    if (refresh_builtin_exports(module) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  return TSV_UNDEFINED;
}

static tsv load_node_console(void) {
  tsllvm_rt_realm_global();
  return realm_console;
}

RT_INLINE void install_builtin_exports(tsv object, enum builtin_module_id id) {
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define BUILTIN_METHOD(owner, name, arity, entry)                              \
  if (id == BUILTIN_MODULE_##owner)                                            \
    define(as_object(object), ascii(#name), native(entry, #name, arity),       \
           DATA_PROPERTY);
#include "tsllvm_intrinsics.def"
#undef BUILTIN_METHOD
}

RT_INLINE tsv new_builtin_module(enum builtin_module_id id) {
  tsv object = tsllvm_rt_object_new();
  install_builtin_exports(object, id);
  return object;
}

static tsv load_node_module(void) {
  return new_builtin_module(BUILTIN_MODULE_module);
}

tsv tsllvm_rt_builtin_fs_promises(uint64_t slot);

static tsv node_fs_promises_get(tsv self, tsv receiver, const tsv *args,
                                uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)count;
  return tsllvm_rt_builtin_fs_promises(0);
}

static tsv load_node_fs(void) {
  tsv module = new_builtin_module(BUILTIN_MODULE_fs);
  define(as_object(module), ascii("Dirent"), node_fs_dirent_constructor(),
         DATA_PROPERTY);
  tsaccessor *promises = heap_alloc_layout(sizeof *promises, HEAP_ACCESSOR);
  *promises =
      (tsaccessor){native(node_fs_promises_get, "get", 0), TSV_UNDEFINED};
  define(as_object(module), ascii("promises"), (uintptr_t)promises,
         ACCESSOR | CONFIGURABLE | ENUMERABLE);
  return module;
}

static tsv load_node_fs_promises(void) {
  return new_builtin_module(BUILTIN_MODULE_fs_promises);
}

static tsv node_paths[2];

static tsv load_node_path(bool windows) {
  if (!node_paths[0]) {
    node_paths[0] = new_builtin_module(BUILTIN_MODULE_path_posix);
    node_paths[1] = new_builtin_module(BUILTIN_MODULE_path_win32);
    for (unsigned i = 0; i < 2; ++i) {
      tsv path = node_paths[i];
      tsobject *object = as_object(path);
      define(object, ascii("sep"), from_str(ascii(i ? "\\" : "/")),
             DATA_PROPERTY);
      define(object, ascii("delimiter"), from_str(ascii(i ? ";" : ":")),
             DATA_PROPERTY);
      define(object, ascii("win32"), node_paths[1], DATA_PROPERTY);
      define(object, ascii("posix"), node_paths[0], DATA_PROPERTY);
      define(object, ascii("_makeLong"),
             get_property(path, ascii("toNamespacedPath")), DATA_PROPERTY);
    }
  }
  return node_paths[windows];
}

static tsv load_node_path_posix(void) { return load_node_path(false); }
static tsv load_node_path_win32(void) { return load_node_path(true); }

static tsv load_node_os(void) {
  tsv module = new_builtin_module(BUILTIN_MODULE_os);
  node_os_value_methods(module);
  tsobject *object = as_object(module);
  define(object, ascii("constants"), node_os_constants(), ENUMERABLE);
  define(object, ascii("EOL"), from_str(ascii("\n")),
         ENUMERABLE | CONFIGURABLE);
  define(object, ascii("devNull"), from_str(ascii("/dev/null")),
         ENUMERABLE | CONFIGURABLE);
  return module;
}

static tsv load_node_url(void) {
  tsv module = new_builtin_module(BUILTIN_MODULE_url);
  define(as_object(module), ascii("URLSearchParams"),
         node_url_params_constructor(), DATA_PROPERTY);
  return module;
}

static tsv load_node_util(void) {
  tsv module = new_builtin_module(BUILTIN_MODULE_util);
  tsv inspect = get_property(module, ascii("inspect"));
  tsv promisify = get_property(module, ascii("promisify"));
  define(as_object(inspect), ascii("custom"), node_inspect_symbol(),
         DATA_PROPERTY);
  define(as_object(promisify), ascii("custom"), node_promisify_symbol(),
         DATA_PROPERTY);
  tsv types = tsllvm_rt_object_new();
#define UTIL_TYPE(name)                                                        \
  define(as_object(types), ascii(#name), native(node_util_##name, #name, 1),   \
         DATA_PROPERTY);
  UTIL_TYPE(isArgumentsObject)
  UTIL_TYPE(isArrayBuffer)
  UTIL_TYPE(isBigIntObject)
  UTIL_TYPE(isBooleanObject)
  UTIL_TYPE(isDate)
  UTIL_TYPE(isGeneratorObject)
  UTIL_TYPE(isMap)
  UTIL_TYPE(isMapIterator)
  UTIL_TYPE(isModuleNamespaceObject)
  UTIL_TYPE(isNativeError)
  UTIL_TYPE(isNumberObject)
  UTIL_TYPE(isPromise)
  UTIL_TYPE(isProxy)
  UTIL_TYPE(isRegExp)
  UTIL_TYPE(isSet)
  UTIL_TYPE(isSetIterator)
  UTIL_TYPE(isSharedArrayBuffer)
  UTIL_TYPE(isStringObject)
  UTIL_TYPE(isSymbolObject)
  UTIL_TYPE(isWeakMap)
  UTIL_TYPE(isWeakSet)
  UTIL_TYPE(isAnyArrayBuffer)
  UTIL_TYPE(isBoxedPrimitive)
  UTIL_TYPE(isArrayBufferView)
  UTIL_TYPE(isDataView)
  UTIL_TYPE(isTypedArray)
  UTIL_TYPE(isUint8Array)
  UTIL_TYPE(isUint8ClampedArray)
  UTIL_TYPE(isUint16Array)
  UTIL_TYPE(isUint32Array)
  UTIL_TYPE(isInt8Array)
  UTIL_TYPE(isInt16Array)
  UTIL_TYPE(isInt32Array)
  UTIL_TYPE(isFloat16Array)
  UTIL_TYPE(isFloat32Array)
  UTIL_TYPE(isFloat64Array)
  UTIL_TYPE(isBigInt64Array)
  UTIL_TYPE(isBigUint64Array)
#undef UTIL_TYPE
  define(as_object(module), ascii("types"), types, DATA_PROPERTY);
  return module;
}

static void define_event_setting(tsobject *object, const char *key, tscode get,
                                 tscode set) {
  tsaccessor *slot = heap_alloc_layout(sizeof *slot, HEAP_ACCESSOR);
  *slot = (tsaccessor){native(get, "get", 0), native(set, "set", 1)};
  define(object, ascii(key), (uintptr_t)slot, ENUMERABLE | ACCESSOR);
}

static tsv load_node_events(void) {
  if (event_emitter_constructor)
    return event_emitter_constructor;
  init_intrinsics();
  event_error_monitor = new_symbol(ascii("events.errorMonitor"));
  event_capture = new_symbol(ascii("kCapture"));
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  event_emitter_proto = prototype;
  tsv ctor = builtin_constructor(node_event_EventEmitter,
                                 node_event_EventEmitter, "EventEmitter", 1, 0);
  event_emitter_constructor = ctor;
  define(as_object(ctor), key_prototype(), prototype, WRITABLE);
  define(as_object(prototype), key_constructor(), ctor,
         WRITABLE | CONFIGURABLE);
  define(as_object(prototype), ascii("_events"), TSV_UNDEFINED, DATA_PROPERTY);
  define(as_object(prototype), ascii("_eventsCount"), from_d(0), DATA_PROPERTY);
  define(as_object(prototype), ascii("_maxListeners"), TSV_UNDEFINED,
         DATA_PROPERTY);
  define(as_object(prototype), event_capture, TSV_FALSE,
         WRITABLE | CONFIGURABLE);
#define NODE_EVENT_METHOD(name, arity, call)                                   \
  define(as_object(prototype), ascii(#name), native(call, #name, arity),       \
         DATA_PROPERTY);
#define NODE_EVENT_ALIAS(name, original)                                       \
  define(as_object(prototype), ascii(#name),                                   \
         get_property(prototype, ascii(#original)), DATA_PROPERTY);
#include "tsllvm_intrinsics.def"
#undef NODE_EVENT_ALIAS
#undef NODE_EVENT_METHOD
  install_builtin_exports(ctor, BUILTIN_MODULE_events);
  tsobject *object = as_object(ctor);
  define(object, ascii("EventEmitter"), ctor, DATA_PROPERTY);
  define(object, ascii("usingDomains"), TSV_FALSE, DATA_PROPERTY);
  define(object, ascii("captureRejectionSymbol"), event_rejection_symbol(),
         DATA_PROPERTY);
  define_event_setting(object, "captureRejections", node_event_capture_get,
                       node_event_capture_set);
  define(object, ascii("errorMonitor"), from_key(event_error_monitor),
         DATA_PROPERTY);
  define_event_setting(object, "defaultMaxListeners",
                       node_event_default_max_get, node_event_default_max_set);
  return ctor;
}

#define BUILTIN_EXPORTS(owner, ...)                                            \
  static const char *const owner##_exports[] = {__VA_ARGS__};
#include "tsllvm_intrinsics.def"
#undef BUILTIN_EXPORTS

// Zero returns the original CommonJS value, UINT64_MAX instantiates the ESM
// facade and positive indices read its live cells.
#define BUILTIN_MODULE(name, load, mode)                                       \
  static tsbuiltin_module builtin_module_##name = {                            \
      .id = BUILTIN_MODULE_##name,                                             \
      .names = name##_exports,                                                 \
      .count = sizeof name##_exports / sizeof *name##_exports};                \
  tsv tsllvm_rt_builtin_##name(uint64_t slot) {                                \
    tsbuiltin_module *module = &builtin_module_##name;                         \
    if (!module->object)                                                       \
      module->object = load();                                                 \
    if (!slot)                                                                 \
      return module->object;                                                   \
    if (slot == UINT64_MAX)                                                    \
      return link_builtin_exports(module);                                     \
    return module->cells && slot <= module->count                              \
               ? module->cells[slot - 1].value                                 \
               : TSV_UNDEFINED;                                                \
  }
#include "tsllvm_intrinsics.def"
#undef BUILTIN_MODULE
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
