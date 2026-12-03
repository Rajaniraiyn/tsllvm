// Error construction and completion. Included by the object model.

#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
static const char *const error_names[ERROR_COUNT] = {
#define ERROR_CONSTRUCTOR(name, kind) [kind] = #name,
#include "../abi/tsllvm_intrinsics.def"
};
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
static tsv make_error_prepare_stack_trace(void);
#ifndef TSLLVM_CONSOLE_COMPILER
static tsv make_error_capture_stack_trace(void);
static void define_error_prototype_stack(tsv prototype);
static void capture_error_stack(tsv error);
#endif

static tsv error_is_error(tsv self __attribute__((unused)),
                          tsv receiver __attribute__((unused)), const tsv *args,
                          uint64_t count,
                          tsv new_target __attribute__((unused))) {
  return from_bool(is_error(tsllvm_rt_arg(args, count, 0)));
}

static tsv make_error_is_error(void) {
  return native(error_is_error, "isError", 1);
}

static tsv make_error(unsigned kind, tsv message, tsv options) {
  tsv value = object_new(error_prototypes[kind], TSV_HEAP_ERROR);
#ifndef TSLLVM_CONSOLE_COMPILER
  bool capture_stack = RT_LINKED(TSLLVM_LINK_STACKS) && stack_top != NULL;
#endif
  if (message != TSV_UNDEFINED) {
    tsstr *string = to_string(message);
    if (!string)
      return TSV_EXCEPTION;
    define(as_object(value), key_message(), from_str(string),
           WRITABLE | CONFIGURABLE);
  }
  if (is_object(options)) {
    tsv found = has_property(options, key_cause());
    if (found == TSV_EXCEPTION)
      return found;
    if (found == TSV_TRUE) {
      tsv cause = get_property(options, key_cause());
      if (cause == TSV_EXCEPTION)
        return cause;
      define(as_object(value), key_cause(), cause, WRITABLE | CONFIGURABLE);
    }
  }
#ifndef TSLLVM_CONSOLE_COMPILER
  if (capture_stack)
    capture_error_stack(value);
#endif
  return value;
}

static tsv error_constructor(unsigned kind);

static tsv make_suppressed_error(const tsv *args, uint64_t count) {
  tsv value = make_error(SUPPRESSED_ERROR, tsllvm_rt_arg(args, count, 2),
                         TSV_UNDEFINED);
  if (value == TSV_EXCEPTION)
    return value;
  define(as_object(value), key_error(), tsllvm_rt_arg(args, count, 0),
         WRITABLE | CONFIGURABLE);
  define(as_object(value), key_suppressed(), tsllvm_rt_arg(args, count, 1),
         WRITABLE | CONFIGURABLE);
  return value;
}

static tsv error_call(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target __attribute__((unused))) {
  (void)receiver;
  for (unsigned kind = 0; kind < ERROR_COUNT; kind++) {
    if (error_constructors[kind] != self)
      continue;
    tsv proto = error_prototypes[kind];
    if (new_target != TSV_UNDEFINED && new_target != self) {
      tsv candidate = get_property(new_target, key_prototype());
      if (candidate == TSV_EXCEPTION)
        return candidate;
      if (is_object(candidate)) {
        proto = candidate;
      } else {
        tsrealm *realm = get_function_realm(new_target);
        if (!realm)
          return TSV_EXCEPTION;
        tsrealm *saved = enter_realm(realm);
        error_constructor(kind);
        proto = error_prototypes[kind];
        leave_realm(saved);
      }
    }
    tsv result = kind == SUPPRESSED_ERROR
                     ? make_suppressed_error(args, n)
                     : make_error(kind, tsllvm_rt_arg(args, n, 0),
                                  tsllvm_rt_arg(args, n, 1));
    if (result != TSV_EXCEPTION)
      as_object(result)->properties.prototype = proto;
    return result;
  }
  abort();
}

static tsv error_constructor(unsigned kind) {
  if (kind >= ERROR_COUNT)
    abort();
  if (!error_prototypes[kind]) {
    bool base = kind == ERROR;
    tsv parent = base ? 0 : error_constructor(ERROR);
    init_intrinsics();
    tsv proto = object_new(base ? object_prototype : error_prototypes[ERROR],
                           TSV_HEAP_OBJECT);
    tsv constructor = 0;
    tsv name;
    // Primitive-only programs can still throw and coerce an Error. They
    // cannot read its constructor or call it through the prototype.
    if (RT_LINKED(TSLLVM_LINK_OBJECTS)) {
      constructor = native(error_call, error_names[kind],
                           kind == SUPPRESSED_ERROR ? 3 : 1);
      init_function(constructor);
      if (parent)
        as_object(constructor)->properties.prototype = parent;
      name = as_function(constructor)->name;
      define(as_object(proto), key_constructor(), constructor,
             WRITABLE | CONFIGURABLE);
      define(as_object(constructor), key_prototype(), proto, 0);
    } else {
      name = from_str(
          str_from_ascii(error_names[kind], strlen(error_names[kind])));
    }
    define(as_object(proto), key_name(), name, WRITABLE | CONFIGURABLE);
    define(as_object(proto), key_message(), from_str(empty_string()),
           WRITABLE | CONFIGURABLE);
    if (base)
      define(as_object(proto), key_tostring(),
             native(error_tostring, "toString", 0), WRITABLE | CONFIGURABLE);
#ifndef TSLLVM_CONSOLE_COMPILER
    if (base && RT_LINKED(TSLLVM_LINK_STACKS))
      define_error_prototype_stack(proto);
#endif
    if (base && constructor) {
#define ERROR_STATIC_METHOD(name, factory)                                     \
  do {                                                                         \
    tsv method = factory();                                                    \
    if (method != TSV_UNDEFINED)                                               \
      define(as_object(constructor), str_from_ascii(#name, sizeof(#name) - 1), \
             method, WRITABLE | CONFIGURABLE);                                 \
  } while (0);
#include "../abi/tsllvm_intrinsics.def"
      define(as_object(constructor), key_stack_trace_limit(), from_d(10),
             WRITABLE | ENUMERABLE | CONFIGURABLE);
    }
    error_prototypes[kind] = proto;
    error_constructors[kind] = constructor;
  }
  return error_constructors[kind];
}

static tsv throw_error_string(unsigned kind, tsv message) {
  tsllvm_rt_raise(make_error(kind, message, TSV_UNDEFINED));
  return TSV_EXCEPTION;
}

static RT_COLD tsv throw_error_wtf8(unsigned kind, const char *message,
                                    size_t length) {
  error_constructor(kind);
  tsstr *text = str_from_wtf8((const uint8_t *)message, length);
  return throw_error_string(kind, from_str(text));
}

static RT_COLD tsv throw_boxed_error(unsigned kind, tsv message) {
  error_constructor(kind);
  return throw_error_string(kind, message);
}

static RT_COLD tsv type_error(const char *message) {
  return throw_error_wtf8(TYPE_ERROR, message, strlen(message));
}

static RT_COLD tsv range_error(const char *message) {
  return throw_error_wtf8(RANGE_ERROR, message, strlen(message));
}

RT_COLD void tsllvm_rt_throw_error(const char *kind, int64_t klen,
                                   const char *msg, int64_t mlen) {
  unsigned index = ERROR;
  for (unsigned candidate = 0; candidate < ERROR_COUNT; ++candidate) {
    const char *name = error_names[candidate];
    if ((size_t)klen == strlen(name) && !memcmp(kind, name, klen)) {
      index = candidate;
      break;
    }
  }
  throw_error_wtf8(index, msg, (size_t)mlen);
}

#ifndef TSLLVM_CONSOLE_COMPILER
static tsstr *ascii(const char *text);
static tsv make_AggregateError(tsv prototype);

static void init_aggregate_error(void) {
  if (aggregate_error_constructor)
    return;
  tsv error = error_constructor(ERROR);
  aggregate_error_prototype =
      object_new(error_prototypes[ERROR], TSV_HEAP_OBJECT);
  aggregate_error_constructor = make_AggregateError(aggregate_error_prototype);
  as_object(aggregate_error_constructor)->properties.prototype = error;
  define(as_object(aggregate_error_prototype), key_name(),
         as_function(aggregate_error_constructor)->name,
         WRITABLE | CONFIGURABLE);
  define(as_object(aggregate_error_prototype), key_message(),
         from_str(empty_string()), WRITABLE | CONFIGURABLE);
}

static tsv make_aggregate_error(tsv errors, tsv message, tsv options,
                                tsv new_target) {
  tsv prototype = aggregate_error_prototype;
  if (new_target != TSV_UNDEFINED &&
      new_target != aggregate_error_constructor) {
    prototype = LAZY_CONSTRUCTOR_PROTOTYPE(
        new_target, aggregate_error_prototype, init_aggregate_error);
    if (prototype == TSV_EXCEPTION)
      return prototype;
  }
  tsv error = make_error(ERROR, message, options);
  if (error != TSV_EXCEPTION) {
    as_object(error)->properties.prototype = prototype;
    if (errors != TSV_HOLE)
      define(as_object(error), ascii("errors"), errors,
             WRITABLE | CONFIGURABLE);
  }
  return error;
}
#endif
