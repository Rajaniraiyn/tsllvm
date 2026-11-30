// Included with the Promise capability and reaction implementation.
static tsv aggregate_error_constructor, aggregate_error_prototype;

static tsv make_aggregate_error(tsv errors, tsv message, tsv options,
                                tsv new_target) {
  tsv prototype = aggregate_error_prototype;
  if (new_target != TSV_UNDEFINED &&
      new_target != aggregate_error_constructor) {
    tsv candidate = get_property(new_target, key_prototype());
    if (candidate == TSV_EXCEPTION)
      return candidate;
    if (is_object(candidate))
      prototype = candidate;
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

PROMISE_NATIVE(aggregate_error_call) {
  tsv error = make_aggregate_error(TSV_HOLE, tsllvm_rt_arg(args, count, 1),
                                   tsllvm_rt_arg(args, count, 2), new_target);
  if (error == TSV_EXCEPTION)
    return error;
  tsiterator_record iterator;
  if (!iterator_open(&iterator, tsllvm_rt_arg(args, count, 0), ":", 1))
    return TSV_EXCEPTION;
  tsv errors = tsllvm_rt_array_new();
  while (!iterator.done) {
    tsv value = iterator_step(&iterator, true);
    if (value == TSV_EXCEPTION)
      return value;
    if (!iterator.done &&
        tsllvm_rt_array_append(errors, value) == TSV_EXCEPTION)
      return iterator_close_throw(&iterator, tsllvm_rt_take_exception());
  }
  define(as_object(error), ascii("errors"), errors, WRITABLE | CONFIGURABLE);
  return error;
}

static void init_aggregate_error(void) {
  if (aggregate_error_constructor)
    return;
  tsv error = tsllvm_rt_error_constructor(ERROR);
  aggregate_error_constructor =
      native(aggregate_error_call, "AggregateError", 2);
  as_function(aggregate_error_constructor)->construct = aggregate_error_call;
  init_function(aggregate_error_constructor);
  as_object(aggregate_error_constructor)->properties.prototype = error;
  aggregate_error_prototype =
      object_new(error_prototypes[ERROR], TSV_HEAP_OBJECT);
  define(as_object(aggregate_error_constructor), key_prototype(),
         aggregate_error_prototype, 0);
  define(as_object(aggregate_error_prototype), key_constructor(),
         aggregate_error_constructor, WRITABLE | CONFIGURABLE);
  define(as_object(aggregate_error_prototype), key_name(),
         from_str(ascii("AggregateError")), WRITABLE | CONFIGURABLE);
  define(as_object(aggregate_error_prototype), key_message(),
         from_str(empty_string()), WRITABLE | CONFIGURABLE);
}

typedef enum {
  COMBINE_ALL,
  COMBINE_SETTLED,
  COMBINE_ANY,
  COMBINE_RACE
} tscombine_mode;

typedef struct {
  tscapability cap;
  tsv values;
  uint64_t remaining;
  tscombine_mode mode;
} tscombine;

typedef struct {
  tscombine *state;
  uint32_t index;
  bool called;
} tscombine_element;

static tsv combine_finish(tscombine *state) {
  tsv value = state->values;
  tsv callback = state->cap.resolve;
  if (state->mode == COMBINE_ANY) {
    init_aggregate_error();
    value = make_aggregate_error(value,
                                 from_str(ascii("All promises were rejected")),
                                 TSV_UNDEFINED, TSV_UNDEFINED);
    callback = state->cap.reject;
  }
  return call_js(callback, TSV_UNDEFINED, &value, 1);
}

static tsv combine_deliver(tscombine_element *element, bool rejected,
                           tsv value) {
  if (element->called)
    return TSV_UNDEFINED;
  element->called = true;
  tscombine *state = element->state;
  if (state->mode == COMBINE_SETTLED) {
    tsv item = tsllvm_rt_object_new();
    define(as_object(item), ascii("status"),
           from_str(ascii(rejected ? "rejected" : "fulfilled")), DATA_PROPERTY);
    define(as_object(item), ascii(rejected ? "reason" : "value"), value,
           DATA_PROPERTY);
    value = item;
  }
  element_define((tsarray *)as_object(state->values), NULL, element->index,
                 value);
  return --state->remaining == 0 ? combine_finish(state) : TSV_UNDEFINED;
}

PROMISE_NATIVE(combine_fulfill) {
  return combine_deliver(promise_data(self), false,
                         tsllvm_rt_arg(args, count, 0));
}

PROMISE_NATIVE(combine_reject) {
  return combine_deliver(promise_data(self), true,
                         tsllvm_rt_arg(args, count, 0));
}

static tsv combine_abrupt(tscapability cap, tsiterator_record *iterator) {
  tsv error = tsllvm_rt_take_exception();
  if (iterator && !iterator->done) {
    iterator_close_throw(iterator, error);
    error = tsllvm_rt_take_exception();
  }
  return call_js(cap.reject, TSV_UNDEFINED, &error, 1) == TSV_EXCEPTION
             ? TSV_EXCEPTION
             : cap.promise;
}

static tsv promise_combine(tsv constructor, tsv iterable, tscombine_mode mode) {
  tscapability cap;
  if (!new_capability(constructor, &cap))
    return TSV_EXCEPTION;
  tsv resolve = get_property(constructor, ascii("resolve"));
  if (resolve == TSV_EXCEPTION)
    return combine_abrupt(cap, NULL);
  if (!is_function(resolve)) {
    type_error("resolve is not a function");
    return combine_abrupt(cap, NULL);
  }
  tsiterator_record iterator;
  if (!iterator_open(&iterator, iterable, ":", 1))
    return combine_abrupt(cap, NULL);
  tscombine *state = NULL;
  if (mode != COMBINE_RACE) {
    state = heap_alloc(sizeof *state);
    *state = (tscombine){cap, tsllvm_rt_array_new(), 1, mode};
  }
  for (;;) {
    tsv value = iterator_step(&iterator, true);
    if (value == TSV_EXCEPTION)
      return combine_abrupt(cap, &iterator);
    if (iterator.done)
      break;
    tsv next = call_js(resolve, constructor, &value, 1);
    if (next == TSV_EXCEPTION)
      return combine_abrupt(cap, &iterator);
    tsv callbacks[2] = {cap.resolve, cap.reject};
    if (state) {
      tsarray *values = (tsarray *)as_object(state->values);
      uint32_t index = values->length;
      if (tsllvm_rt_array_append(state->values, TSV_UNDEFINED) == TSV_EXCEPTION)
        return combine_abrupt(cap, &iterator);
      tscombine_element *element = heap_alloc(sizeof *element);
      *element = (tscombine_element){.state = state, .index = index};
      if (mode != COMBINE_ANY)
        callbacks[0] = promise_builtin(combine_fulfill, "", 1, element);
      if (mode != COMBINE_ALL)
        callbacks[1] = promise_builtin(combine_reject, "", 1, element);
      ++state->remaining;
    }
    if (invoke_then(next, callbacks, 2) == TSV_EXCEPTION)
      return combine_abrupt(cap, &iterator);
  }
  if (state && --state->remaining == 0 &&
      combine_finish(state) == TSV_EXCEPTION)
    return combine_abrupt(cap, NULL);
  return cap.promise;
}

#define COMBINE_METHOD(name, display, kind)                                    \
  PROMISE_NATIVE(name) {                                                       \
    if (!is_object(receiver)) {                                                \
      type_error("Promise." display " called on non-object");                  \
      return TSV_EXCEPTION;                                                    \
    }                                                                          \
    return promise_combine(receiver, tsllvm_rt_arg(args, count, 0), kind);     \
  }
COMBINE_METHOD(promise_all, "all", COMBINE_ALL)
COMBINE_METHOD(promise_all_settled, "allSettled", COMBINE_SETTLED)
COMBINE_METHOD(promise_any, "any", COMBINE_ANY)
COMBINE_METHOD(promise_race, "race", COMBINE_RACE)
#undef COMBINE_METHOD

static void define_promise_static_methods(void) {
  static const struct {
    const char *name;
    tscode entry;
    unsigned arity;
  } methods[] = {{"resolve", promise_static_resolve, 1},
                 {"reject", promise_static_reject, 1},
                 {"all", promise_all, 1},
                 {"allSettled", promise_all_settled, 1},
                 {"any", promise_any, 1},
                 {"race", promise_race, 1},
                 {"withResolvers", promise_with_resolvers, 0}};
  for (size_t i = 0; i < sizeof methods / sizeof *methods; ++i)
    define(as_object(promise_constructor), ascii(methods[i].name),
           native(methods[i].entry, methods[i].name, methods[i].arity),
           WRITABLE | CONFIGURABLE);
}
