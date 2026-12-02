// ECMA-262 Promise state, resolving functions, capabilities and reactions.
typedef struct tspromise tspromise;
typedef struct tsrejection tsrejection;
typedef struct tsreaction tsreaction;
typedef void (*tsdelivery)(void *, bool, tsv);

typedef enum {
  DELIVER_THEN,
  DELIVER_IMPORT,
  DELIVER_ASYNC_FRAME,
  DELIVER_MANAGED,
  DELIVER_MODULE,
  DELIVER_ITERATOR,
} tsdelivery_kind;

enum { PROMISE_PENDING, PROMISE_FULFILLED, PROMISE_REJECTED };

STATIC_STR(key_then, "then")
STATIC_STR(key_resolve, "resolve")
STATIC_STR(key_reject, "reject")
STATIC_STR(key_promise, "promise")

struct tsreaction {
  tsjob job;
  tsdelivery deliver;
  void *target;
  tsv value;
  tsdelivery_kind kind;
  bool rejected;
};

struct tspromise {
  tsobject object;
  tsjobs reactions;
  tsv value;
  union {
    tsrejection *pending_rejection;
    uint64_t rejection_id;
  } host_rejection;
  unsigned state;
  bool handled, reported;
};

typedef struct {
  tsv promise, resolve, reject;
} tscapability;

static void init_promise(void);
static void init_aggregate_error(void);
static void note_rejection(tspromise *, bool handled);

static tsstr *promise_receiver_description(tsv value) {
  return is_array(value) ? ascii("[object Array]") : diagnostic_value(value);
}

static tspromise *as_promise(tsv value) {
  return is_plain_object(value) &&
                 as_object(value)->header.kind == TSV_HEAP_PROMISE
             ? (tspromise *)as_object(value)
             : NULL;
}

static tspromise *new_promise(tsv prototype) {
  tspromise *promise = heap_alloc_layout(sizeof *promise, HEAP_PROMISE);
  *promise = (tspromise){.object = {.header = {0, 0, TSV_HEAP_PROMISE},
                                    .properties = {.prototype = prototype}}};
  return promise;
}

static void run_reaction(tsjob *job) {
  tsreaction *reaction = (tsreaction *)job;
  reaction->deliver(reaction->target, reaction->rejected, reaction->value);
  free(reaction);
}

static void enqueue_reaction(tsreaction *reaction, bool rejected, tsv value) {
  reaction->value = value;
  reaction->rejected = rejected;
  enqueue_job(&microtasks, &reaction->job);
}

static tsreaction *new_reaction(tsdelivery_kind kind, tsdelivery deliver,
                                void *target) {
  tsreaction *reaction = heap_alloc_external(sizeof *reaction);
  *reaction = (tsreaction){.job = {.run = run_reaction,
                                   .realm = capture_realm(),
                                   .kind = JOB_REACTION},
                           .deliver = deliver,
                           .target = target,
                           .kind = kind};
  return reaction;
}

static void subscribe(tspromise *promise, tsdelivery_kind kind,
                      tsdelivery deliver, void *target) {
  if (!promise)
    abort();
  tsreaction *reaction = new_reaction(kind, deliver, target);
  if (promise->state == PROMISE_PENDING) {
    enqueue_job(&promise->reactions, &reaction->job);
  } else {
    bool rejected = promise->state == PROMISE_REJECTED;
    enqueue_reaction(reaction, rejected, promise->value);
    if (rejected && !promise->handled)
      note_rejection(promise, true);
  }
  promise->handled = true;
}

static void settle(tspromise *promise, bool rejected, tsv value) {
  promise->state = rejected ? PROMISE_REJECTED : PROMISE_FULFILLED;
  promise->value = value;
  if (rejected && !promise->handled)
    note_rejection(promise, false);
  tsjob *job;
  while ((job = take_job(&promise->reactions)))
    enqueue_reaction((tsreaction *)job, rejected, value);
}

static tsv promise_builtin(tscode code, uint64_t arity, void *data) {
  tsv function = tsllvm_rt_closure(code, from_str(empty_string()),
                                   from_str(native_source()), arity, 0, 1);
  capture_slot(function, 0)->value = (uintptr_t)data;
  return function;
}

static void *promise_data(tsv fn) {
  return (void *)(uintptr_t)capture_slot(fn, 0)->value;
}

typedef struct {
  tspromise *promise;
  bool called;
} tsresolving;

typedef struct {
  tsjob job;
  tspromise *promise;
  tsv thenable, then;
} tsadoption;

static void resolve_promise(tspromise *, tsv);
static void resolving_functions(tspromise *, tsv *, tsv *);

static void run_adoption(tsjob *job) {
  tsadoption *adoption = (tsadoption *)job;
  tsv args[2];
  resolving_functions(adoption->promise, &args[0], &args[1]);
  if (call_js(adoption->then, adoption->thenable, args, 2) == TSV_EXCEPTION) {
    tsv error = tsllvm_rt_take_exception();
    call_js(args[1], TSV_UNDEFINED, &error, 1);
  }
  free(adoption);
}

static void enqueue_adoption(tspromise *promise, tsv thenable, tsv then) {
  tsadoption *job = heap_alloc_external(sizeof *job);
  *job = (tsadoption){.job = {.run = run_adoption, .kind = JOB_ADOPTION},
                      .promise = promise,
                      .thenable = thenable,
                      .then = then};
  enqueue_job(&microtasks, &job->job);
}

static void resolve_promise(tspromise *promise, tsv value) {
  if (value == boxed_object(promise)) {
    type_error("Chaining cycle detected for promise #<Promise>");
    settle(promise, true, tsllvm_rt_take_exception());
    return;
  }
  if (is_object(value)) {
    tsv then = get_property(value, key_then());
    if (then == TSV_EXCEPTION) {
      settle(promise, true, tsllvm_rt_take_exception());
      return;
    }
    if (is_function(then)) {
      enqueue_adoption(promise, value, then);
      return;
    }
  }
  settle(promise, false, value);
}

#define PROMISE_NATIVE(name)                                                   \
  static tsv name(tsv self __attribute__((unused)),                            \
                  tsv receiver __attribute__((unused)),                        \
                  const tsv *args __attribute__((unused)),                     \
                  uint64_t count __attribute__((unused)), NATIVE_NEW_TARGET)

PROMISE_NATIVE(promise_resolver) {
  tsresolving *state = promise_data(self);
  if (!state->called) {
    state->called = true;
    resolve_promise(state->promise, tsllvm_rt_arg(args, count, 0));
  }
  return TSV_UNDEFINED;
}

PROMISE_NATIVE(promise_rejecter) {
  tsresolving *state = promise_data(self);
  if (!state->called) {
    state->called = true;
    settle(state->promise, true, tsllvm_rt_arg(args, count, 0));
  }
  return TSV_UNDEFINED;
}

static void resolving_functions(tspromise *promise, tsv *resolve, tsv *reject) {
  tsresolving *state = heap_alloc_layout(sizeof *state, HEAP_RESOLVING);
  *state = (tsresolving){.promise = promise};
  *resolve = promise_builtin(promise_resolver, 1, state);
  *reject = promise_builtin(promise_rejecter, 1, state);
}

PROMISE_NATIVE(promise_construct) {
  tsv executor = tsllvm_rt_arg(args, count, 0);
  if (!is_function(executor))
    return PROPERTY_ERROR(ascii("Promise resolver "),
                          promise_receiver_description(executor),
                          ascii(" is not a function"));
  tsv prototype =
      LAZY_CONSTRUCTOR_PROTOTYPE(new_target, promise_prototype, init_promise);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  tspromise *promise = new_promise(prototype);
  tsv callbacks[2];
  resolving_functions(promise, &callbacks[0], &callbacks[1]);
  if (call_js(executor, TSV_UNDEFINED, callbacks, 2) == TSV_EXCEPTION) {
    tsv error = tsllvm_rt_take_exception();
    call_js(callbacks[1], TSV_UNDEFINED, &error, 1);
  }
  return boxed_object(promise);
}

PROMISE_NATIVE(promise_call) {
  type_error("Promise constructor cannot be invoked without 'new'");
  return TSV_EXCEPTION;
}

PROMISE_NATIVE(capability_executor) {
  tscapability *capability = promise_data(self);
  if (capability->resolve != TSV_UNDEFINED ||
      capability->reject != TSV_UNDEFINED) {
    type_error("Promise executor has already been invoked with non-undefined "
               "arguments");
    return TSV_EXCEPTION;
  }
  capability->resolve = tsllvm_rt_arg(args, count, 0);
  capability->reject = tsllvm_rt_arg(args, count, 1);
  return TSV_UNDEFINED;
}

static bool new_capability(tsv constructor, tscapability *result) {
  if (!is_constructor(constructor)) {
    PROPERTY_ERROR(promise_receiver_description(constructor),
                   ascii(" is not a constructor"));
    return false;
  }
  if (constructor == promise_constructor) {
    tspromise *promise = new_promise(promise_prototype);
    result->promise = boxed_object(promise);
    resolving_functions(promise, &result->resolve, &result->reject);
    return true;
  }
  // A user constructor can save the executor and call it after returning.
  tscapability *captured = heap_alloc_layout(sizeof *captured, HEAP_CAPABILITY);
  *captured = (tscapability){.resolve = TSV_UNDEFINED, .reject = TSV_UNDEFINED};
  tsv executor = promise_builtin(capability_executor, 2, captured);
  captured->promise = construct(constructor, constructor, &executor, 1);
  if (captured->promise == TSV_EXCEPTION)
    return false;
  if (!is_function(captured->resolve) || !is_function(captured->reject)) {
    type_error("Promise resolve or reject function is not callable");
    return false;
  }
  *result = *captured;
  return true;
}

static tsv species_constructor(tsv value) {
  tsv ctor = get_property(value, key_constructor());
  if (ctor == TSV_EXCEPTION)
    return ctor;
  if (ctor == TSV_UNDEFINED)
    return promise_constructor;
  if (!is_object(ctor)) {
    type_error("The .constructor property is not an object");
    return TSV_EXCEPTION;
  }
  tsv species = get_property(ctor, well_known_species());
  if (species == TSV_EXCEPTION)
    return species;
  if (nullish(species))
    return promise_constructor;
  if (!is_constructor(species)) {
    type_error("object.constructor[Symbol.species] is not a constructor");
    return TSV_EXCEPTION;
  }
  return species;
}

static tsv promise_resolve_value(tsv ctor, tsv value) {
  if (as_promise(value)) {
    tsv actual = get_property(value, key_constructor());
    if (actual == TSV_EXCEPTION || actual == ctor)
      return actual == ctor ? value : TSV_EXCEPTION;
  }
  if (ctor == promise_constructor) {
    tspromise *promise = new_promise(promise_prototype);
    // Thenable adoption creates the JS resolving functions when it runs.
    resolve_promise(promise, value);
    return boxed_object(promise);
  }
  tscapability cap;
  if (!new_capability(ctor, &cap))
    return TSV_EXCEPTION;
  return call_js(cap.resolve, TSV_UNDEFINED, &value, 1) == TSV_EXCEPTION
             ? TSV_EXCEPTION
             : cap.promise;
}

PROMISE_NATIVE(promise_static_resolve) {
  if (!is_object(receiver)) {
    type_error("PromiseResolve called on non-object");
    return TSV_EXCEPTION;
  }
  return promise_resolve_value(receiver, tsllvm_rt_arg(args, count, 0));
}

PROMISE_NATIVE(promise_static_reject) {
  if (!is_object(receiver)) {
    type_error("PromiseReject called on non-object");
    return TSV_EXCEPTION;
  }
  tsv value = tsllvm_rt_arg(args, count, 0);
  if (receiver == promise_constructor) {
    tspromise *promise = new_promise(promise_prototype);
    settle(promise, true, value);
    return boxed_object(promise);
  }
  tscapability cap;
  if (!new_capability(receiver, &cap))
    return TSV_EXCEPTION;
  return call_js(cap.reject, TSV_UNDEFINED, &value, 1) == TSV_EXCEPTION
             ? TSV_EXCEPTION
             : cap.promise;
}

PROMISE_NATIVE(promise_try) {
  if (!is_object(receiver))
    return type_error("Promise.try called on non-object");
  tscapability cap;
  if (!new_capability(receiver, &cap))
    return TSV_EXCEPTION;
  tsv callback = tsllvm_rt_arg(args, count, 0);
  tsv result = TSV_EXCEPTION;
  if (is_function(callback))
    result = call_js(callback, TSV_UNDEFINED, count ? args + 1 : args,
                     count ? count - 1 : 0);
  else
    array_callback_error(callback);
  tsv settle = cap.resolve;
  if (result == TSV_EXCEPTION) {
    settle = cap.reject;
    result = tsllvm_rt_take_exception();
  }
  return call_js(settle, TSV_UNDEFINED, &result, 1) == TSV_EXCEPTION
             ? TSV_EXCEPTION
             : cap.promise;
}

PROMISE_NATIVE(promise_with_resolvers) {
  if (!is_object(receiver)) {
    type_error("Promise.withResolvers called on non-object");
    return TSV_EXCEPTION;
  }
  tscapability cap;
  if (!new_capability(receiver, &cap))
    return TSV_EXCEPTION;
  tsv result = tsllvm_rt_object_new();
  define(as_object(result), key_promise(), cap.promise, DATA_PROPERTY);
  define(as_object(result), key_resolve(), cap.resolve, DATA_PROPERTY);
  define(as_object(result), key_reject(), cap.reject, DATA_PROPERTY);
  return result;
}

typedef struct {
  tscapability cap;
  tsv fulfilled, rejected;
} tsthen;

static void then_delivery(void *target, bool rejected, tsv value) {
  tsthen *then = target;
  tsv handler = rejected ? then->rejected : then->fulfilled;
  if (is_function(handler)) {
    value = call_js(handler, TSV_UNDEFINED, &value, 1);
    rejected = value == TSV_EXCEPTION;
    if (rejected)
      value = tsllvm_rt_take_exception();
  }
  tsv callback = rejected ? then->cap.reject : then->cap.resolve;
  free(then);
  if (call_js(callback, TSV_UNDEFINED, &value, 1) == TSV_EXCEPTION)
    tsllvm_rt_report_exception();
}

PROMISE_NATIVE(promise_then) {
  tspromise *promise = as_promise(receiver);
  if (!promise)
    return PROPERTY_ERROR(
        ascii("Method Promise.prototype.then called on incompatible receiver "),
        promise_receiver_description(receiver));
  tsv ctor = species_constructor(receiver);
  tscapability capability;
  if (ctor == TSV_EXCEPTION || !new_capability(ctor, &capability))
    return TSV_EXCEPTION;
  tsthen *reaction = heap_alloc_external(sizeof *reaction);
  *reaction = (tsthen){capability, tsllvm_rt_arg(args, count, 0),
                       tsllvm_rt_arg(args, count, 1)};
  subscribe(promise, DELIVER_THEN, then_delivery, reaction);
  return capability.promise;
}

static tsv invoke_then(tsv value, const tsv *args, uint64_t count) {
  if (nullish(value))
    return tsllvm_rt_object_get(value, from_str(key_then()), NULL);
  tsv then = get_property(value, key_then());
  if (then == TSV_EXCEPTION)
    return then;
  if (!is_function(then)) {
    array_callback_error(then);
    return TSV_EXCEPTION;
  }
  return call_js(then, value, args, count);
}

PROMISE_NATIVE(promise_catch) {
  tsv callbacks[] = {TSV_UNDEFINED, tsllvm_rt_arg(args, count, 0)};
  return invoke_then(receiver, callbacks, 2);
}

typedef struct {
  tsv callback, constructor;
  bool rejected;
} tsfinally;

typedef struct {
  tsv value;
  bool rejected;
} tsfinally_value;

PROMISE_NATIVE(finally_original) {
  tsfinally_value *data = promise_data(self);
  if (data->rejected) {
    tsllvm_rt_raise(data->value);
    return TSV_EXCEPTION;
  }
  return data->value;
}

PROMISE_NATIVE(finally_handler) {
  tsfinally *data = promise_data(self);
  tsv result = call_js(data->callback, TSV_UNDEFINED, NULL, 0);
  if (result == TSV_EXCEPTION)
    return result;
  tsv promise = promise_resolve_value(data->constructor, result);
  if (promise == TSV_EXCEPTION)
    return promise;
  tsfinally_value *saved = heap_alloc_layout(sizeof *saved, HEAP_FINALLY_VALUE);
  *saved = (tsfinally_value){tsllvm_rt_arg(args, count, 0), data->rejected};
  tsv fulfilled = promise_builtin(finally_original, 0, saved);
  return invoke_then(promise, &fulfilled, 1);
}

PROMISE_NATIVE(promise_finally) {
  if (!is_object(receiver)) {
    type_error("Promise.prototype.finally called on non-object");
    return TSV_EXCEPTION;
  }
  tsv ctor = species_constructor(receiver);
  if (ctor == TSV_EXCEPTION)
    return ctor;
  tsv on_finally = tsllvm_rt_arg(args, count, 0);
  tsv callbacks[] = {on_finally, on_finally};
  if (is_function(on_finally)) {
    for (unsigned i = 0; i < 2; ++i) {
      tsfinally *handler = heap_alloc_layout(sizeof *handler, HEAP_FINALLY);
      *handler = (tsfinally){on_finally, ctor, i != 0};
      callbacks[i] = promise_builtin(finally_handler, 1, handler);
    }
  }
  return invoke_then(receiver, callbacks, 2);
}

PROMISE_NATIVE(promise_species) { return receiver; }

tsv tsllvm_rt_await_pristine(void) {
  init_promise();
  return from_bool(promise_constructor_cell.valid && promise_then_cell.valid);
}

tsv tsllvm_rt_await_prepare(tsv value) {
  if (!is_object(value))
    return value;
  init_promise();
  if (as_promise(value)) {
    tsobject *object = as_object(value);
    if (promise_constructor_cell.valid &&
        object->properties.prototype == promise_prototype &&
        own_slot(object, key_constructor()) == MISSING_SLOT)
      return value;
    tsv ctor = get_property(value, key_constructor());
    if (ctor == TSV_EXCEPTION)
      return ctor;
    if (ctor == promise_constructor)
      return value;
  }
  tsv then = get_property(value, key_then());
  if (then == TSV_EXCEPTION) {
    tspromise *promise = new_promise(promise_prototype);
    settle(promise, true, tsllvm_rt_take_exception());
    return boxed_object(promise);
  }
  if (!is_function(then) && !as_promise(value))
    return value;
  tspromise *promise = new_promise(promise_prototype);
  if (is_function(then))
    enqueue_adoption(promise, value, then);
  else
    settle(promise, false, value);
  return boxed_object(promise);
}

static void subscribe_await(tsv value, tsdelivery_kind kind, tsdelivery deliver,
                            void *target) {
  tspromise *promise = as_promise(value);
  if (promise) {
    subscribe(promise, kind, deliver, target);
    return;
  }
  enqueue_reaction(new_reaction(kind, deliver, target), false, value);
}

#include "tsllvm_async_disposable_stack.c"
#include "tsllvm_promise_combinators.c"

#define ASYNC_CONSTRUCTOR(name, arity, call, construct, init, holder)          \
  static tsv make_##name(tsv prototype) {                                      \
    return builtin_constructor(call, construct, #name, arity, prototype);      \
  }
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#include "tsllvm_intrinsics.def"
#undef ASYNC_CONSTRUCTOR

static void init_promise(void) {
  if (promise_constructor)
    return;
  init_intrinsics();
  promise_prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  promise_constructor = make_Promise(promise_prototype);
  define(as_object(promise_prototype), well_known_toStringTag(),
         from_str(ascii("Promise")), CONFIGURABLE);
#define PROMISE_METHOD(owner, name, arity, entry)                              \
  install_builtin_method(owner, #name, entry, arity);
#define PROMISE_SYMBOL_GETTER(owner, name, entry)                              \
  builtin_getter(owner, well_known_##name(), entry, "get [Symbol." #name "]");
#include "tsllvm_intrinsics.def"
#undef PROMISE_SYMBOL_GETTER
#undef PROMISE_METHOD
  watch_property(as_object(promise_prototype), key_constructor(),
                 &promise_constructor_cell);
  watch_property(as_object(promise_prototype), key_then(), &promise_then_cell);
}
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE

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
