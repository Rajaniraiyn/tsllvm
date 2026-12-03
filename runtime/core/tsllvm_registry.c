// Core prototype and realm registration from the intrinsic manifest.

RT_INLINE bool constructor_available(enum intrinsic_id id) {
  switch (id) {
#define REALM_FAMILY(name, family)                                             \
  case INTR_##name:                                                            \
    return RT_LINKED(TSLLVM_LINK_##family);
#include "../abi/tsllvm_realm_bindings.def"
  default:
    return true;
  }
}

static void init_core_intrinsics(void) {
  builtin_ObjectPrototype = object_prototype;
  builtin_FunctionPrototype = function_prototype;
  builtin_BooleanPrototype = box_primitive_prototype(TSV_FALSE);
  builtin_NumberPrototype = box_primitive_prototype(from_d(0));
  builtin_StringPrototype = box_primitive_prototype(from_str(empty_string()));
  builtin_SymbolPrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_RegExpPrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_IteratorPrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  if (RT_LINKED(TSLLVM_LINK_COLLECTIONS))
    init_collection_prototypes();
  builtin_RegExpStringIteratorPrototype =
      object_new(builtin_IteratorPrototype, TSV_HEAP_OBJECT);
  if (RT_LINKED(TSLLVM_LINK_BINARY))
    init_binary_prototypes();
  builtin_BigIntPrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  if (RT_LINKED(TSLLVM_LINK_DATE))
    builtin_DatePrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  if (RT_LINKED(TSLLVM_LINK_DISPOSAL))
    builtin_DisposableStackPrototype =
        object_new(object_prototype, TSV_HEAP_OBJECT);
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)          \
  if (constructor_available(INTR_##name))                                      \
    builtin_##name = builtin_constructor(handler, construct_handler, #name,    \
                                         arity, builtin_##name##Prototype);
#define METHOD(owner, name, arity, handler, effects)                           \
  if (builtin_##owner)                                                         \
    install_builtin_method(builtin_##owner, #name, handler, arity);
#ifndef TSLLVM_CONSOLE_COMPILER
#define OPTIONAL_METHOD(owner, name, arity, handler, effects, available)       \
  if (available())                                                             \
    install_builtin_method(builtin_##owner, #name, handler, arity);
#endif
#define ALIAS(owner, name, target)                                             \
  if (builtin_##owner)                                                         \
    define(as_object(builtin_##owner), ascii(#name),                           \
           get_property(builtin_##owner, ascii(#target)),                      \
           WRITABLE | CONFIGURABLE);
#define SYMBOL_METHOD(owner, name, arity, handler, effects, flags)             \
  if (builtin_##owner)                                                         \
    define(as_object(builtin_##owner), well_known_##name(),                    \
           native(handler, "[Symbol." #name "]", arity), flags);
#define SYMBOL_ALIAS(owner, symbol, target)                                    \
  if (builtin_##owner)                                                         \
    define(as_object(builtin_##owner), well_known_##symbol(),                  \
           get_property(builtin_##owner, ascii(#target)),                      \
           WRITABLE | CONFIGURABLE);
#define INTRINSIC_TAG(owner, tag)                                              \
  if (builtin_##owner)                                                         \
    define(as_object(builtin_##owner), well_known_toStringTag(),               \
           from_str(ascii(tag)), CONFIGURABLE);
#define NUMBER_CONSTANT(name, value)                                           \
  define(as_object(builtin_Number), ascii(#name), from_d(value), 0);
#define GETTER(owner, name, handler, effects)                                  \
  if (builtin_##owner)                                                         \
    builtin_getter(builtin_##owner, ascii(#name), handler, "get " #name);
#define SYMBOL_GETTER(owner, name, handler, effects)                           \
  if (builtin_##owner)                                                         \
    builtin_getter(builtin_##owner, well_known_##name(), handler,              \
                   "get [Symbol." #name "]");
#define WELL_KNOWN(name)                                                       \
  define(as_object(builtin_Symbol), ascii(#name),                              \
         from_key(well_known_##name()), 0);
#include "../abi/tsllvm_intrinsics.def"
#ifndef TSLLVM_CONSOLE_COMPILER
  if (RT_LINKED(TSLLVM_LINK_OBJECTS))
    init_iterator_helpers();
#endif
  if (RT_LINKED(TSLLVM_LINK_COLLECTIONS))
    watch_collection_iterators();
  if (RT_LINKED(TSLLVM_LINK_BINARY))
    finish_binary_prototypes();
  watch_property(as_object(builtin_IteratorPrototype), well_known_iterator(),
                 &iterator_identity_cell);
}

#ifndef TSLLVM_CONSOLE_COMPILER
#include "../abi/tsllvm_realm_bindings.h"

RT_HIDDEN uint8_t tsllvm_rt_realm_roots[TSLLVM_REALM_BINDING_COUNT] = {
#define REALM_BINDING(name) [TSLLVM_REALM_##name] = 1,
#include "../abi/tsllvm_realm_bindings.def"
};

static bool realm_keeps(enum tsllvm_realm_binding binding) {
  return tsllvm_rt_realm_roots[binding] != 0 &&
         (binding != TSLLVM_REALM_global || current_realm() == &primary_realm);
}
typedef struct tsintrinsic {
  tsv function;
  tswatchpoint slot;
  const tswatchpoint *binding;
} tsintrinsic;

// Each realm owns its mutable cells. Console metadata is immutable.
static tsintrinsic primary_intrinsics[INTRINSIC_COUNT];

static tsintrinsic *realm_intrinsics(void) {
  return current_realm() == &primary_realm ? primary_intrinsics
                                           : active_realm->state_intrinsics;
}

#define intrinsics (realm_intrinsics())

#include "tsllvm_eval.c"

STATIC_STR(console_key, "console")

int32_t tsllvm_rt_intrinsic_pristine(uint64_t id) {
  if (id >= INTRINSIC_COUNT)
    return false;
  tsintrinsic *intrinsic = &intrinsics[id];
  return !realm_global || (intrinsic->slot.valid &&
                           (!intrinsic->binding || intrinsic->binding->valid));
}

static tsv forward_console(unsigned dependency, const tsv *args, uint64_t n,
                           bool apply) {
  tsintrinsic *target = &intrinsics[dependency];
  tsv method = get_property(realm_console, target->slot.key);
  if (method == TSV_EXCEPTION)
    return method;
  if (!is_function(method)) {
    if (apply && method == TSV_UNDEFINED)
      type_error("Function.prototype.apply was called on undefined, which is "
                 "undefined and not a function");
    else if (!apply)
      type_error("this.log is not a function");
    else
      type_error("Function.prototype.apply was called on a non-function");
    return TSV_EXCEPTION;
  }
  tsv result = enter_callable(method, realm_console, args, n, TSV_UNDEFINED);
  return result == TSV_EXCEPTION ? result : TSV_UNDEFINED;
}

static bool console_method_overridden(enum intrinsic_id id) {
  return RT_LINKED(TSLLVM_LINK_OBJECTS) && realm_console &&
         !intrinsics[id].slot.valid;
}

static tsv count_log(tsv message) {
  if (console_method_overridden(INTR_log))
    return forward_console(INTR_log, &message, 1, false);
  tsllvm_rt_console_one(1, message, true);
  return TSV_UNDEFINED;
}

static tsv assert_warn(const tsv *args, uint64_t n) {
  if (!console_has_line(TS_CONSOLE_ASSERT, args, n))
    return TSV_UNDEFINED;
  tsv *forwarded = xrealloc(NULL, (n ? n : 1) * sizeof *forwarded);
  uint64_t used;
  if (n > 1 && is_str(args[1])) {
    tsstr *message = str_concat(ascii("Assertion failed: "), as_str(args[1]));
    if (!message) {
      free(forwarded);
      return TSV_EXCEPTION;
    }
    forwarded[0] = from_str(message);
    used = n - 1;
    if (n > 2)
      memcpy(forwarded + 1, args + 2, (n - 2) * sizeof *forwarded);
  } else {
    forwarded[0] = from_str(ascii("Assertion failed"));
    used = n ? n : 1;
    if (n > 1)
      memcpy(forwarded + 1, args + 1, (n - 1) * sizeof *forwarded);
  }
  tsv result = forward_console(INTR_warn, forwarded, used, true);
  free(forwarded);
  return result;
}

static tsv dispatch_console(enum ts_console_method method, const tsv *args,
                            uint64_t count) {
  if (method == TS_CONSOLE_GROUP_END) {
    tsllvm_rt_console_group_end();
  } else if (method == TS_CONSOLE_COUNT || method == TS_CONSOLE_COUNT_RESET) {
    return count_label(tsllvm_rt_arg(args, count, 0),
                       method == TS_CONSOLE_COUNT_RESET, console_indent,
                       count_log);
  } else if (method == TS_CONSOLE_ASSERT &&
             console_method_overridden(INTR_warn)) {
    return assert_warn(args, count);
  } else if (method == TS_CONSOLE_GROUP && count &&
             console_method_overridden(INTR_log)) {
    tsv result = forward_console(INTR_log, args, count, true);
    if (result == TSV_EXCEPTION)
      return result;
    tsllvm_rt_console_group();
  } else if ((method == TS_CONSOLE_LOG || method == TS_CONSOLE_ERROR) &&
             count == 1) {
    tsllvm_rt_console_one(method == TS_CONSOLE_LOG ? 1 : 2, args[0], true);
  } else {
    tsllvm_rt_console(method, args, count, true);
  }
  return tsllvm_rt_console_status();
}

static tsv native_console_call(tsv self, tsv receiver, const tsv *args,
                               uint64_t count, NATIVE_NEW_TARGET) {
  (void)receiver;
  enum ts_console_method formatter = capture_slot(self, 0)->value;
  return dispatch_console(formatter, args, count);
}

// Materialized functions call the same implementations through the
// receiver-aware JavaScript calling convention.
#define BUILTIN_ENTRY(id, symbol, call)                                        \
  tsv symbol(const tsv *args, uint64_t count) { return call; }
#include "../abi/tsllvm_intrinsic_entries.def"

#define MATH_METHOD(name, arity, policy, entry, llvm)                          \
  static tsv math_##name##_call(tsv self, tsv receiver, const tsv *args,       \
                                uint64_t count, NATIVE_NEW_TARGET) {           \
    (void)self;                                                                \
    (void)receiver;                                                            \
    return tsllvm_rt_math_##name(args, count);                                 \
  }
#include "../abi/tsllvm_intrinsics.def"

static void install_math(tsv global) {
  tsv math = realm_keeps(TSLLVM_REALM_Math)
                 ? object_new(object_prototype, TSV_HEAP_OBJECT)
                 : 0;
#define MATH_METHOD(name, arity, policy, entry, llvm)                          \
  if (math) {                                                                  \
    tsstr *key = ascii(#name);                                                 \
    tsintrinsic *intrinsic = &intrinsics[INTR_Math_##name];                    \
    intrinsic->function = native(math_##name##_call, #name, arity);            \
    intrinsic->binding = &math_binding;                                        \
    define(as_object(math), key, intrinsic->function,                          \
           WRITABLE | CONFIGURABLE);                                           \
    watch_property(as_object(math), key, &intrinsic->slot);                    \
  }
#define MATH_CONSTANT(name, value)                                             \
  if (math)                                                                    \
    define(as_object(math), ascii(#name), from_d(value), 0);
#define NUMBER_GLOBAL(name, entry)                                             \
  if (realm_keeps(TSLLVM_REALM_##name))                                        \
    install_builtin_method(global, #name, entry, 1);
#include "../abi/tsllvm_intrinsics.def"
  if (!math)
    return;
  define(as_object(math), well_known_toStringTag(), from_str(ascii("Math")),
         CONFIGURABLE);
  tsstr *key = ascii("Math");
  define(as_object(global), key, math, WRITABLE | CONFIGURABLE);
  watch_property(as_object(global), key, &math_binding);
}

static tsv materialize_console(void) {
  static const struct {
    enum intrinsic_id id;
    enum ts_console_method formatter;
    const char *name;
  } methods[] = {
#define CONSOLE(js_name, method, args, effects, specialization)                \
  {INTR_##js_name, TS_CONSOLE_##method, #js_name},
#include "../abi/tsllvm_intrinsics.def"
  };

  // Node's console has an intermediate prototype.
  tsv console = object_new(object_new(object_prototype, TSV_HEAP_OBJECT),
                           TSV_HEAP_OBJECT);
  for (size_t i = 0; i < sizeof methods / sizeof *methods; i++) {
    tsintrinsic *intrinsic = &intrinsics[methods[i].id];
    tsstr *name = ascii(methods[i].name);
    intrinsic->binding = &console_binding;
    intrinsic->function = tsllvm_rt_closure(native_console_call, from_str(name),
                                            from_str(native_source()), 0, 0, 1);
    capture_slot(intrinsic->function, 0)->value = methods[i].formatter;
    define(as_object(console), name, intrinsic->function, DATA_PROPERTY);
    watch_property(as_object(console), name, &intrinsic->slot);
  }
  return console;
}

tsv tsllvm_rt_realm_global(void) {
  if (!realm_global) {
    init_intrinsics();
    if (current_realm() != &primary_realm) {
      active_realm->state_intrinsics =
          heap_alloc_layout(sizeof primary_intrinsics, HEAP_LEAF);
      memset(active_realm->state_intrinsics, 0, sizeof primary_intrinsics);
    }
    tsv console = realm_keeps(TSLLVM_REALM_console) ? materialize_console() : 0;
    tsv global = object_new(object_new(object_prototype, TSV_HEAP_OBJECT),
                            TSV_HEAP_OBJECT);
    if (console) {
      define(as_object(global), console_key(), console,
             WRITABLE | CONFIGURABLE);
      watch_property(as_object(global), console_key(), &console_binding);
    }
#define NAMESPACE(name)                                                        \
  const tswatchpoint *binding_##name = &namespace_binding_##name;              \
  tsv holder_##name = 0;                                                       \
  if (realm_keeps(TSLLVM_REALM_##name)) {                                      \
    holder_##name = object_new(object_prototype, TSV_HEAP_OBJECT);             \
    define(as_object(holder_##name), well_known_toStringTag(),                 \
           from_str(ascii(#name)), CONFIGURABLE);                              \
    define(as_object(global), ascii(#name), holder_##name,                     \
           WRITABLE | CONFIGURABLE);                                           \
    watch_property(as_object(global), ascii(#name),                            \
                   &namespace_binding_##name);                                 \
  }
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)          \
  const tswatchpoint *binding_##name __attribute__((unused)) =                 \
      &intrinsics[INTR_##name].slot;                                           \
  tsv holder_##name __attribute__((unused)) = builtin_##name;                  \
  if (holder_##name && realm_keeps(TSLLVM_REALM_##name)) {                     \
    intrinsics[INTR_##name].function = holder_##name;                          \
    define(as_object(global), ascii(#name), holder_##name,                     \
           WRITABLE | CONFIGURABLE);                                           \
    watch_property(as_object(global), ascii(#name),                            \
                   &intrinsics[INTR_##name].slot);                             \
  }
#define REALM_ACCESSOR(name, get, set, family, attrs, suffix)                  \
  if (RT_LINKED(TSLLVM_LINK_##family) && realm_keeps(TSLLVM_REALM_##name))     \
    builtin_accessor_with_attrs(global, ascii(#name),                          \
                                native(get, "get" suffix, 0),                  \
                                native(set, "set" suffix, 1), attrs);
#define REALM_CONSTANT(name, entry) REALM_VALUE(name, entry, 0)
#define OPTIONAL_REALM_VALUE(name, entry)                                      \
  if (entry)                                                                   \
  REALM_VALUE(name, entry, WRITABLE | CONFIGURABLE)
#define ERROR_CONSTRUCTOR(name, kind)                                          \
  REALM_VALUE(name, error_constructor(kind), WRITABLE | CONFIGURABLE)
#define REALM_VALUE(name, entry, flags)                                        \
  if (realm_keeps(TSLLVM_REALM_##name))                                        \
    define(as_object(global), ascii(#name), entry, flags);
#define GLOBAL_METHOD(owner, name, arity, handler, effects)                    \
  if (holder_##owner && realm_keeps(TSLLVM_REALM_##owner)) {                   \
    tsstr *key = ascii(#name);                                                 \
    tsintrinsic *entry = &intrinsics[INTR_##owner##_##name];                   \
    entry->function = native(handler, #name, arity);                           \
    entry->binding = binding_##owner;                                          \
    define(as_object(holder_##owner), key, entry->function,                    \
           WRITABLE | CONFIGURABLE);                                           \
    watch_property(as_object(holder_##owner), key, &entry->slot);              \
  }
#include "../abi/tsllvm_intrinsics.def"
    install_math(global);
    realm_console = console;
    realm_global = global;
  }
  return realm_global;
}

tsv tsllvm_rt_intrinsic_value(uint64_t id) {
  tsllvm_rt_realm_global();
  return id < INTRINSIC_COUNT ? intrinsics[id].function : TSV_UNDEFINED;
}

tsv tsllvm_rt_sloppy_receiver(tsv receiver) {
  return nullish(receiver) ? tsllvm_rt_realm_global() : to_object(receiver);
}

tsv tsllvm_rt_realm_get(const uint8_t *name, uint64_t length,
                        uint64_t allow_missing) {
  tsv global = tsllvm_rt_realm_global();
  tsstr *key = str_from_wtf8(name, length);
  tsrealm_lexical *lexical = find_realm_lexical(key);
  if (lexical)
    return lexical_value(lexical);
  tsv value = get_property_impl(global, key, global, NULL, true, NULL);
  if (value != TSV_HOLE)
    return value;
  if (allow_missing)
    return TSV_UNDEFINED;
  char *message = xrealloc(NULL, length + sizeof " is not defined");
  memcpy(message, name, length);
  memcpy(message + length, " is not defined", sizeof " is not defined");
  throw_error_wtf8(REFERENCE_ERROR, message,
                   length + sizeof " is not defined" - 1);
  free(message);
  return TSV_EXCEPTION;
}
#endif
