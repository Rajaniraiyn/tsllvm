// The iterator helper objects share the ordinary synchronous iterator record
// and completion operations. A suspended helper owns its input records.

typedef struct {
  tsobject object;
  tsiterator_record source;
} tswrapped_iterator;

typedef enum {
  ITER_HELP_MAP,
  ITER_HELP_FILTER,
  ITER_HELP_TAKE,
  ITER_HELP_DROP,
  ITER_HELP_FLAT_MAP,
  ITER_HELP_CONCAT,
  ITER_HELP_REDUCE,
  ITER_HELP_TO_ARRAY,
  ITER_HELP_FOR_EACH,
  ITER_HELP_SOME,
  ITER_HELP_EVERY,
  ITER_HELP_FIND,
} tsiterator_helper_mode;

typedef struct {
  tsv object, method;
} tsiterable;

typedef struct {
  tsobject object;
  tsiterator_record source, inner;
  tsv callback;
  double index, remaining;
  uint64_t concat_index, concat_count;
  tsiterator_helper_mode mode;
  bool running, closed, inner_open;
  tsiterable concat[];
} tsiterator_helper;

#define ITER_NATIVE(name)                                                      \
  static tsv name(tsv self __attribute__((unused)),                            \
                  tsv receiver __attribute__((unused)),                        \
                  const tsv *args __attribute__((unused)),                     \
                  uint64_t n __attribute__((unused)), NATIVE_NEW_TARGET)

ITER_NATIVE(iterator_class_call) {
  type_error("Constructor Iterator requires 'new'");
  return TSV_EXCEPTION;
}

ITER_NATIVE(iterator_class_construct) {
  if (new_target == self) {
    type_error("Abstract class Iterator not directly constructable");
    return TSV_EXCEPTION;
  }
  tsv prototype = CONSTRUCTOR_PROTOTYPE(new_target, builtin_IteratorPrototype);
  return prototype == TSV_EXCEPTION ? prototype
                                    : object_new(prototype, TSV_HEAP_OBJECT);
}

static bool iterator_direct(tsiterator_record *record, tsv source) {
  tsv next = get_property(source, key_next());
  if (next == TSV_EXCEPTION)
    return false;
  *record = (tsiterator_record){.iterator = source, .next = next};
  return true;
}

static bool flatten_iterator(tsiterator_record *record, tsv source,
                             bool accept_string) {
  if (!is_object(source) && !(accept_string && is_str(source))) {
    type_error(accept_string
                   ? "Iterator.from called on non-object"
                   : "Iterator.prototype.flatMap called on non-object");
    return false;
  }
  tsv method = get_property(source, well_known_iterator());
  if (method == TSV_EXCEPTION)
    return false;
  if (nullish(method)) {
    if (!is_object(source)) {
      iterator_bad_value(source);
      return false;
    }
    return iterator_direct(record, source);
  }
  if (!is_function(method)) {
    PROPERTY_ERROR(
        ascii("'"), diagnostic_value(method),
        ascii("' returned for property 'Symbol(Symbol.iterator)' of object '"),
        diagnostic_value(source), ascii("' is not a function"));
    return false;
  }
  return iterator_from_named_method(record, source, method,
                                    "#<Object> is not iterable");
}

ITER_NATIVE(iterator_class_from) {
  tsiterator_record record;
  if (!flatten_iterator(&record, tsllvm_rt_arg(args, n, 0), true))
    return TSV_EXCEPTION;
  tsv instance = ordinary_has_instance(record.iterator, builtin_Iterator);
  if (instance != TSV_FALSE)
    return instance == TSV_EXCEPTION ? instance : record.iterator;

  tswrapped_iterator *wrapper =
      heap_alloc_layout(sizeof *wrapper, HEAP_WRAPPED_ITERATOR);
  *wrapper = (tswrapped_iterator){
      .object = {.header = {0, 0, TSV_HEAP_WRAPPED_ITERATOR},
                 .properties = {.prototype = builtin_WrappedIteratorPrototype}},
      .source = record};
  return boxed_object(wrapper);
}

static tsv iterator_return_method(tsv source, bool ending_result) {
  tsv method = get_property(source, key_return());
  if (method == TSV_EXCEPTION)
    return method;
  if (nullish(method))
    return ending_result ? iterator_result(TSV_UNDEFINED, true) : TSV_UNDEFINED;
  if (!is_function(method)) {
    array_callback_error(method);
    return TSV_EXCEPTION;
  }
  tsv result = call_js(method, source, NULL, 0);
  return result == TSV_EXCEPTION || ending_result ? result : TSV_UNDEFINED;
}

ITER_NATIVE(wrapped_iterator_next) {
  if (!has_object_kind(receiver, TSV_HEAP_WRAPPED_ITERATOR))
    return PROPERTY_ERROR(
        ascii("Method %WrapForValidIteratorPrototype%.next called on "
              "incompatible receiver "),
        diagnostic_value(receiver));
  tsiterator_record *source =
      &((tswrapped_iterator *)as_object(receiver))->source;
  if (!is_function(source->next)) {
    array_callback_error(source->next);
    return TSV_EXCEPTION;
  }
  return call_js(source->next, source->iterator, NULL, 0);
}

ITER_NATIVE(wrapped_iterator_return) {
  if (!has_object_kind(receiver, TSV_HEAP_WRAPPED_ITERATOR))
    return PROPERTY_ERROR(
        ascii("Method %WrapForValidIteratorPrototype%.return called on "
              "incompatible receiver "),
        diagnostic_value(receiver));
  return iterator_return_method(
      ((tswrapped_iterator *)as_object(receiver))->source.iterator, true);
}

ITER_NATIVE(iterator_dispose) {
  return iterator_return_method(receiver, false);
}

static tsiterator_helper *new_iterator_helper(tsiterator_helper_mode mode,
                                              uint64_t concat_count) {
  if (concat_count >
      (SIZE_MAX - sizeof(tsiterator_helper)) / sizeof(tsiterable))
    fatal("too many iterator inputs");
  size_t bytes = concat_count * sizeof(tsiterable);
  tsiterator_helper *helper =
      heap_alloc_layout(sizeof *helper + bytes, HEAP_ITERATOR_HELPER);
  *helper = (tsiterator_helper){
      .object = {.header = {0, 0, TSV_HEAP_ITERATOR_HELPER},
                 .properties = {.prototype = builtin_IteratorHelperPrototype}},
      .concat_count = concat_count,
      .mode = mode};
  // Resolving each input can run JS before the later slots are populated.
  memset(helper->concat, 0, bytes);
  return helper;
}

ITER_NATIVE(iterator_class_concat) {
  tsiterator_helper *helper = new_iterator_helper(ITER_HELP_CONCAT, n);
  for (uint64_t i = 0; i < n; ++i) {
    tsv object = args[i];
    if (!is_object(object)) {
      type_error("Iterator.concat called on non-object");
      return TSV_EXCEPTION;
    }
    tsv method = get_property(object, well_known_iterator());
    if (method == TSV_EXCEPTION)
      return method;
    if (nullish(method))
      return PROPERTY_ERROR(diagnostic_value(object),
                            ascii(" is not iterable"));
    if (!is_function(method))
      return PROPERTY_ERROR(
          ascii("'"), diagnostic_value(method),
          ascii(
              "' returned for property 'Symbol(Symbol.iterator)' of object '"),
          diagnostic_value(object), ascii("' is not a function"));
    helper->concat[i] = (tsiterable){object, method};
  }
  return boxed_object(helper);
}

static tsv helper_close(tsiterator_helper *helper) {
  if (helper->inner_open && iterator_close(&helper->inner) == TSV_EXCEPTION) {
    if (helper->mode == ITER_HELP_FLAT_MAP)
      return iterator_close_throw(&helper->source, tsllvm_rt_take_exception());
    return TSV_EXCEPTION;
  }
  if (helper->mode == ITER_HELP_CONCAT)
    return TSV_UNDEFINED;
  return iterator_close(&helper->source);
}

static tsv helper_value(tsiterator_helper *helper) {
  for (;;) {
    if (helper->inner_open) {
      tsv value = iterator_step(&helper->inner, true);
      if (value == TSV_EXCEPTION)
        return helper->mode == ITER_HELP_FLAT_MAP
                   ? iterator_close_throw(&helper->source,
                                          tsllvm_rt_take_exception())
                   : value;
      if (!helper->inner.done)
        return iterator_result(value, false);
      helper->inner_open = false;
    }

    if (helper->mode == ITER_HELP_CONCAT) {
      if (helper->concat_index == helper->concat_count)
        break;
      tsiterable input = helper->concat[helper->concat_index++];
      if (!iterator_from_method(&helper->inner, input.object, input.method))
        return TSV_EXCEPTION;
      helper->inner_open = true;
      continue;
    }

    if (helper->mode == ITER_HELP_TAKE && helper->remaining == 0) {
      if (iterator_close(&helper->source) == TSV_EXCEPTION)
        return TSV_EXCEPTION;
      break;
    }
    bool drop = helper->mode == ITER_HELP_DROP && helper->remaining > 0;
    tsv value = iterator_step(&helper->source, !drop);
    if (value == TSV_EXCEPTION)
      return value;
    if (helper->source.done)
      break;
    if (drop) {
      --helper->remaining;
      continue;
    }
    if (helper->mode == ITER_HELP_TAKE || helper->mode == ITER_HELP_DROP) {
      if (helper->mode == ITER_HELP_TAKE)
        --helper->remaining;
      return iterator_result(value, false);
    }

    tsv arguments[] = {value, from_d(helper->index++)};
    tsv output = call_js(helper->callback, TSV_UNDEFINED, arguments, 2);
    if (output == TSV_EXCEPTION)
      return iterator_close_throw(&helper->source, tsllvm_rt_take_exception());
    if (helper->mode == ITER_HELP_MAP)
      return iterator_result(output, false);
    if (helper->mode == ITER_HELP_FILTER) {
      if (truthy(output))
        return iterator_result(value, false);
    } else {
      if (!flatten_iterator(&helper->inner, output, false))
        return iterator_close_throw(&helper->source,
                                    tsllvm_rt_take_exception());
      helper->inner_open = true;
    }
  }
  helper->closed = true;
  return iterator_result(TSV_UNDEFINED, true);
}

static tsv resume_iterator_helper(tsv receiver, bool closing) {
  if (!has_object_kind(receiver, TSV_HEAP_ITERATOR_HELPER))
    return PROPERTY_ERROR(ascii("Method Iterator Helper.prototype."),
                          ascii(closing ? "return" : "next"),
                          ascii(" called on incompatible receiver "),
                          diagnostic_value(receiver));
  tsiterator_helper *helper = (tsiterator_helper *)as_object(receiver);
  if (helper->running) {
    type_error("Generator is already running");
    return TSV_EXCEPTION;
  }
  if (helper->closed)
    return iterator_result(TSV_UNDEFINED, true);
  helper->running = true;
  tsv result = closing ? helper_close(helper) : helper_value(helper);
  helper->running = false;
  if (closing || result == TSV_EXCEPTION)
    helper->closed = true;
  return closing && result != TSV_EXCEPTION
             ? iterator_result(TSV_UNDEFINED, true)
             : result;
}

ITER_NATIVE(iterator_helper_next) {
  return resume_iterator_helper(receiver, false);
}
ITER_NATIVE(iterator_helper_return) {
  return resume_iterator_helper(receiver, true);
}

static tsv apply_iterator_method(tsv receiver, const tsv *args, uint64_t n,
                                 const char *name,
                                 tsiterator_helper_mode mode) {
  if (!is_object(receiver))
    return PROPERTY_ERROR(ascii("Iterator.prototype."), ascii(name),
                          ascii(" called on non-object"));
  tsiterator_record source = {.iterator = receiver};
  bool limited = mode == ITER_HELP_TAKE || mode == ITER_HELP_DROP;
  tsv callback = tsllvm_rt_arg(args, n, 0);
  double limit = 0;
  if (limited) {
    if (!numeric_value(callback, &limit))
      return iterator_close_throw(&source, tsllvm_rt_take_exception());
    limit = trunc(limit);
    if (isnan(limit) || limit < 0) {
      tsstr *message = str_concat(diagnostic_value(from_d(limit)),
                                  ascii(" must be positive"));
      error_constructor(RANGE_ERROR);
      tsv error = make_error(RANGE_ERROR, from_str(message), TSV_UNDEFINED);
      return iterator_close_throw(&source, error);
    }
  } else if (mode != ITER_HELP_TO_ARRAY && !is_function(callback)) {
    array_callback_error(callback);
    return iterator_close_throw(&source, tsllvm_rt_take_exception());
  }
  if (!iterator_direct(&source, receiver))
    return TSV_EXCEPTION;

  if (mode <= ITER_HELP_FLAT_MAP) {
    tsiterator_helper *helper = new_iterator_helper(mode, 0);
    helper->source = source;
    helper->callback = callback;
    helper->remaining = limit;
    return boxed_object(helper);
  }
  if (mode == ITER_HELP_TO_ARRAY)
    return tsllvm_rt_iterator_collect(&source);

  double index = 0;
  tsv accumulator = tsllvm_rt_arg(args, n, 1);
  if (mode == ITER_HELP_REDUCE && n < 2) {
    accumulator = iterator_step(&source, true);
    if (accumulator == TSV_EXCEPTION)
      return accumulator;
    if (source.done) {
      type_error("Reduce of a done iterator with no initial value");
      return TSV_EXCEPTION;
    }
    index = 1;
  }
  for (;;) {
    tsv value = iterator_step(&source, true);
    if (value == TSV_EXCEPTION)
      return value;
    if (source.done)
      break;
    tsv arguments[] = {accumulator, value, from_d(index++)};
    bool reduce = mode == ITER_HELP_REDUCE;
    tsv output =
        call_js(callback, TSV_UNDEFINED, arguments + !reduce, reduce ? 3 : 2);
    if (output == TSV_EXCEPTION)
      return iterator_close_throw(&source, tsllvm_rt_take_exception());
    if (reduce)
      accumulator = output;
    bool hit = truthy(output);
    if ((mode == ITER_HELP_SOME && hit) || (mode == ITER_HELP_EVERY && !hit) ||
        (mode == ITER_HELP_FIND && hit)) {
      if (iterator_close(&source) == TSV_EXCEPTION)
        return TSV_EXCEPTION;
      return mode == ITER_HELP_FIND ? value : from_bool(hit);
    }
  }
  if (mode == ITER_HELP_REDUCE)
    return accumulator;
  if (mode == ITER_HELP_SOME || mode == ITER_HELP_EVERY)
    return from_bool(mode == ITER_HELP_EVERY);
  return TSV_UNDEFINED;
}

#define ITER_METHOD(entry, name, mode)                                         \
  ITER_NATIVE(iterator_##entry) {                                              \
    return apply_iterator_method(receiver, args, n, name, ITER_HELP_##mode);   \
  }
ITER_METHOD(map, "map", MAP)
ITER_METHOD(filter, "filter", FILTER)
ITER_METHOD(take, "take", TAKE)
ITER_METHOD(drop, "drop", DROP)
ITER_METHOD(flat_map, "flatMap", FLAT_MAP)
ITER_METHOD(reduce, "reduce", REDUCE)
ITER_METHOD(to_array, "toArray", TO_ARRAY)
ITER_METHOD(for_each, "forEach", FOR_EACH)
ITER_METHOD(some, "some", SOME)
ITER_METHOD(every, "every", EVERY)
ITER_METHOD(find, "find", FIND)
#undef ITER_METHOD

static tsv iterator_prototype_set(tsv receiver, tsstr *key, tsv value) {
  if (!is_object(receiver)) {
    return PROPERTY_ERROR(ascii("set Iterator.prototype."),
                          symbol_key(key) ? ascii("[Symbol.toStringTag]") : key,
                          ascii(" called on non-object"));
  }
  if (receiver == builtin_IteratorPrototype)
    return PROPERTY_ERROR(ascii("Cannot assign to read only property '"),
                          symbol_key(key) ? ascii("Symbol(Symbol.toStringTag)")
                                          : key,
                          ascii("' of object '[object Object]'"));
  uint64_t own = own_slot(object_storage(receiver), key);
  if (own != MISSING_SLOT)
    return tsllvm_rt_object_set(receiver, from_key(key), value, true);
  return define_own_or_throw(
      receiver, key,
      (requested_descriptor){.value = value,
                             .flags = DATA_PROPERTY,
                             .present = DATA_PROPERTY | HAS_VALUE});
}

ITER_NATIVE(iterator_get_constructor) { return builtin_Iterator; }
ITER_NATIVE(iterator_set_constructor) {
  tsv result = iterator_prototype_set(receiver, key_constructor(),
                                      tsllvm_rt_arg(args, n, 0));
  return result == TSV_EXCEPTION ? result : TSV_UNDEFINED;
}
ITER_NATIVE(iterator_get_tag) { return from_str(ascii("Iterator")); }
ITER_NATIVE(iterator_set_tag) {
  tsv result = iterator_prototype_set(receiver, well_known_toStringTag(),
                                      tsllvm_rt_arg(args, n, 0));
  return result == TSV_EXCEPTION ? result : TSV_UNDEFINED;
}
#undef ITER_NATIVE

static void init_iterator_helpers(void) {
  builtin_WrappedIteratorPrototype =
      object_new(builtin_IteratorPrototype, TSV_HEAP_OBJECT);
  builtin_IteratorHelperPrototype =
      object_new(builtin_IteratorPrototype, TSV_HEAP_OBJECT);
#define ITERATOR_HELPERS
#define ITERATOR_CONSTRUCTOR(name, arity, call, construct, effects)            \
  builtin_##name = builtin_constructor(call, construct, #name, arity,          \
                                       builtin_##name##Prototype);
#define LAZY_METHOD(owner, name, arity, handler, effects)                      \
  do {                                                                         \
    static tsnative_method method = {#name, arity, handler, 0};                \
    if (current_realm() == &primary_realm)                                     \
      define(as_object(builtin_##owner), ascii(#name), (uintptr_t)&method,     \
             WRITABLE | CONFIGURABLE | NATIVE_PROPERTY);                       \
    else                                                                       \
      install_builtin_method(builtin_##owner, #name, handler, arity);          \
  } while (0);
#define ACCESSOR(owner, name, get, set, effects)                               \
  builtin_accessor(builtin_##owner, ascii(#name),                              \
                   native(get, "get " #name, 0),                               \
                   native(set, "set " #name, 1));
#define SYMBOL_ACCESSOR(owner, name, get, set, effects)                        \
  builtin_accessor(builtin_##owner, well_known_##name(),                       \
                   native(get, "get [Symbol." #name "]", 0),                   \
                   native(set, "set [Symbol." #name "]", 1));
#define INTRINSIC_TAG(owner, tag)                                              \
  define(as_object(builtin_##owner), well_known_toStringTag(),                 \
         from_str(ascii(tag)), CONFIGURABLE);
#define SYMBOL_METHOD(owner, name, arity, handler, effects, flags)             \
  define(as_object(builtin_##owner), well_known_##name(),                      \
         native(handler, "[Symbol." #name "]", arity), flags);
#include "tsllvm_intrinsics.def"
#undef SYMBOL_METHOD
#undef INTRINSIC_TAG
#undef SYMBOL_ACCESSOR
#undef ACCESSOR
#undef LAZY_METHOD
#undef ITERATOR_CONSTRUCTOR
#undef ITERATOR_HELPERS
}
