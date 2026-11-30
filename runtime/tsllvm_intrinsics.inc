#ifndef TSLLVM_CONSOLE_COMPILER
typedef struct {
  const char *name;
  enum ts_console_method formatter;
  tsv function;
  tswatchpoint slot;
  const tswatchpoint *binding;
} tsintrinsic;

static tswatchpoint console_binding, math_binding;

#define NAMESPACE(name) static tswatchpoint namespace_binding_##name;
#define CONSOLE(js_name, method, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
#undef NAMESPACE

static tsintrinsic intrinsics[INTRINSIC_COUNT] = {
#define CONSOLE(js_name, method, args, effects, specialization)                \
  [INTR_##js_name] = {.name = #js_name,                                        \
                      .formatter = TS_CONSOLE_##method,                        \
                      .binding = &console_binding},
#define CONSTRUCTOR(js_name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
};

static tsv realm_global, realm_console;
#include "tsllvm_eval.inc"

STATIC_STR(console_key, "console")
STATIC_STR(global_this_key, "globalThis")
STATIC_STR(native_source, "function () { [native code] }")

int32_t tsllvm_rt_intrinsic_pristine(uint64_t id) {
  if (id >= INTRINSIC_COUNT)
    return false;
  tsintrinsic *intrinsic = &intrinsics[id];
  return !realm_global || (intrinsic->slot.valid &&
                           (!intrinsic->binding || intrinsic->binding->valid));
}

static tsv dispatch_console(uint64_t id, const tsv *args, uint64_t count);

tsv tsllvm_rt_intrinsic_call(uint64_t id, const tsv *args, uint64_t count) {
  switch (id) {
#define CONSOLE(name, method, args_policy, effects, specialization)            \
  case INTR_##name:                                                            \
    return dispatch_console(INTR_##name, args, count);
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)          \
  case INTR_##name:                                                            \
    return handler(TSV_UNDEFINED, TSV_UNDEFINED, args, count, TSV_UNDEFINED);
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define GLOBAL_METHOD(owner, name, arity, handler, effects)                    \
  case INTR_##owner##_##name:                                                  \
    return handler(TSV_UNDEFINED, TSV_UNDEFINED, args, count, TSV_UNDEFINED);
#define INTERNAL(name, handler)                                                \
  case INTR_##name:                                                            \
    return handler(args, count);
#include "tsllvm_intrinsics.def"
#undef INTERNAL
#undef GLOBAL_METHOD
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
  default:
    return TSV_UNDEFINED;
  }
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
  tsv result =
      as_function(method)->code(method, realm_console, args, n, TSV_UNDEFINED);
  return result == TSV_EXCEPTION ? result : TSV_UNDEFINED;
}

static tsv count_log(tsv message) {
  if (realm_console && !intrinsics[INTR_log].slot.valid)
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

static tsv dispatch_console(uint64_t id, const tsv *args, uint64_t count) {
  enum ts_console_method method = intrinsics[id].formatter;
  if (method == TS_CONSOLE_GROUP_END) {
    tsllvm_rt_console_group_end();
  } else if (method == TS_CONSOLE_COUNT || method == TS_CONSOLE_COUNT_RESET) {
    return count_label(tsllvm_rt_arg(args, count, 0),
                       method == TS_CONSOLE_COUNT_RESET, console_indent,
                       count_log);
  } else if (method == TS_CONSOLE_ASSERT && realm_console &&
             !intrinsics[INTR_warn].slot.valid) {
    return assert_warn(args, count);
  } else if (method == TS_CONSOLE_GROUP && count && realm_console &&
             !intrinsics[INTR_log].slot.valid) {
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
  return dispatch_console(capture_slot(self, 0)->value, args, count);
}

#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define MATH_METHOD(name, arity, policy, entry, llvm)                          \
  static tsv math_##name##_call(tsv self, tsv receiver, const tsv *args,       \
                                uint64_t count, NATIVE_NEW_TARGET) {           \
    (void)self;                                                                \
    (void)receiver;                                                            \
    return tsllvm_rt_math_##name(args, count);                                 \
  }
#include "tsllvm_intrinsics.def"
#undef MATH_METHOD
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE

static void install_math(tsv global) {
  tsv math = object_new(object_prototype, TSV_HEAP_OBJECT);
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define MATH_METHOD(name, arity, policy, entry, llvm)                          \
  {                                                                            \
    tsstr *key = ascii(#name);                                                 \
    tsintrinsic *intrinsic = &intrinsics[INTR_Math_##name];                    \
    intrinsic->function = native(math_##name##_call, #name, arity);            \
    intrinsic->binding = &math_binding;                                        \
    define(as_object(math), key, intrinsic->function,                          \
           WRITABLE | CONFIGURABLE);                                           \
    watch_property(as_object(math), key, &intrinsic->slot);                    \
  }
#define MATH_CONSTANT(name, value)                                             \
  define(as_object(math), ascii(#name), from_d(value), 0);
#define NUMBER_GLOBAL(name, entry)                                             \
  define(as_object(global), ascii(#name), native(entry, #name, 1),             \
         WRITABLE | CONFIGURABLE);
#include "tsllvm_intrinsics.def"
#undef NUMBER_GLOBAL
#undef MATH_CONSTANT
#undef MATH_METHOD
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
  define(as_object(math), well_known_toStringTag(), from_str(ascii("Math")),
         CONFIGURABLE);
  tsstr *key = ascii("Math");
  define(as_object(global), key, math, WRITABLE | CONFIGURABLE);
  watch_property(as_object(global), key, &math_binding);
}

tsv tsllvm_rt_realm_global(void) {
  if (!realm_global) {
    init_intrinsics();
    // Node's global and console each have an intermediate prototype.
    tsv console = object_new(object_new(object_prototype, TSV_HEAP_OBJECT),
                             TSV_HEAP_OBJECT);
    for (unsigned i = 0; i < INTRINSIC_COUNT; i++) {
      tsintrinsic *intrinsic = &intrinsics[i];
      if (intrinsic->binding != &console_binding)
        continue;
      tsstr *name = ascii(intrinsic->name);
      intrinsic->function =
          tsllvm_rt_closure(native_console_call, from_str(name),
                            from_str(native_source()), 0, 0, 1);
      capture_slot(intrinsic->function, 0)->value = i;
      define(as_object(console), name, intrinsic->function, DATA_PROPERTY);
      watch_property(as_object(console), name, &intrinsic->slot);
    }
    tsv global = object_new(object_new(object_prototype, TSV_HEAP_OBJECT),
                            TSV_HEAP_OBJECT);
    define(as_object(global), console_key(), console, WRITABLE | CONFIGURABLE);
    watch_property(as_object(global), console_key(), &console_binding);
    define(as_object(global), global_this_key(), global,
           WRITABLE | CONFIGURABLE);
    define(as_object(global), ascii("global"), global, DATA_PROPERTY);
    define(as_object(global), ascii("undefined"), TSV_UNDEFINED, 0);
    define(as_object(global), ascii("Infinity"), from_d(INFINITY), 0);
    define(as_object(global), ascii("NaN"), from_d(NAN), 0);
    realm_eval = native(eval_call, "eval", 1);
    define(as_object(global), ascii("eval"), realm_eval,
           WRITABLE | CONFIGURABLE);
#define CONSOLE(js_name, method, args, effects, specialization)
#define NAMESPACE(name)                                                        \
  const tswatchpoint *binding_##name = &namespace_binding_##name;              \
  tsv holder_##name = object_new(object_prototype, TSV_HEAP_OBJECT);           \
  define(as_object(holder_##name), well_known_toStringTag(),                   \
         from_str(ascii(#name)), CONFIGURABLE);                                \
  define(as_object(global), ascii(#name), holder_##name,                       \
         WRITABLE | CONFIGURABLE);                                             \
  watch_property(as_object(global), ascii(#name), &namespace_binding_##name);
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)          \
  const tswatchpoint *binding_##name __attribute__((unused)) =                 \
      &intrinsics[INTR_##name].slot;                                           \
  tsv holder_##name __attribute__((unused)) = builtin_##name;                  \
  intrinsics[INTR_##name].function = holder_##name;                            \
  define(as_object(global), ascii(#name), builtin_##name,                      \
         WRITABLE | CONFIGURABLE);                                             \
  watch_property(as_object(global), ascii(#name),                              \
                 &intrinsics[INTR_##name].slot);
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define GLOBAL_METHOD(owner, name, arity, handler, effects)                    \
  do {                                                                         \
    tsstr *key = ascii(#name);                                                 \
    tsintrinsic *entry = &intrinsics[INTR_##owner##_##name];                   \
    entry->function = native(handler, #name, arity);                           \
    entry->binding = binding_##owner;                                          \
    define(as_object(holder_##owner), key, entry->function,                    \
           WRITABLE | CONFIGURABLE);                                           \
    watch_property(as_object(holder_##owner), key, &entry->slot);              \
  } while (0);
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef ALIAS
#undef CONSOLE
#undef CONSTRUCTOR
#undef METHOD
#undef NAMESPACE
#undef GLOBAL_METHOD
    tsstr *parse_int = ascii("parseInt");
    tsstr *parse_float = ascii("parseFloat");
    define(as_object(global), parse_int,
           get_property(builtin_Number, parse_int), WRITABLE | CONFIGURABLE);
    define(as_object(global), parse_float,
           get_property(builtin_Number, parse_float), WRITABLE | CONFIGURABLE);
    define(as_object(global), ascii("Array"), tsllvm_rt_array_constructor(),
           WRITABLE | CONFIGURABLE);
    define(as_object(global), ascii("EvalError"),
           tsllvm_rt_error_constructor(EVAL_ERROR), WRITABLE | CONFIGURABLE);
    install_math(global);
    realm_console = console;
    realm_global = global;
  }
  return realm_global;
}

// Expose the original module object independently of the mutable global slot.
#define BUILTIN_MODULE(name, object, aliases, exports)                         \
  tsv tsllvm_rt_##object(void) {                                               \
    tsllvm_rt_realm_global();                                                  \
    return object;                                                             \
  }
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
#undef BUILTIN_MODULE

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
  uint64_t index;
  tsobject *holder = lookup(global, key, &index);
  if (holder)
    return get_own(holder, index, global);
  if (allow_missing)
    return TSV_UNDEFINED;
  char *message = xrealloc(NULL, length + sizeof " is not defined");
  memcpy(message, name, length);
  memcpy(message + length, " is not defined", sizeof " is not defined");
  tsllvm_rt_throw_error("ReferenceError", 14, message,
                        length + sizeof " is not defined" - 1);
  free(message);
  return TSV_EXCEPTION;
}
#endif
