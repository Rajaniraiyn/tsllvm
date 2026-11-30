// Share resource records with synchronous disposal and suspend via Promise
// jobs.

typedef struct {
  tspromise *promise;
  tsdisposable_resource *resources;
  tsv error;
  bool awaited, needs_await, failed;
} tsasync_disposal;

static tsasync_disposal *new_async_disposal(tsdisposable_resource **resources,
                                            tspromise *promise, tsv error) {
  tsasync_disposal *state =
      heap_alloc_layout(sizeof *state, HEAP_ASYNC_DISPOSAL);
  *state = (tsasync_disposal){
      .promise = promise, .resources = *resources, .error = error};
  *resources = NULL;
  return state;
}

static void record_disposal_error(tsasync_disposal *state, tsv error) {
  state->failed = true;
  state->error = append_disposal_error(state->error, error);
}

// A synchronous fallback resolves or rejects an internal promise. Its
// synchronous return value must never be inspected or assimilated.
static tsv fallback_awaitable(tsv result) {
  tsv error =
      result == TSV_EXCEPTION ? tsllvm_rt_take_exception() : TSV_UNDEFINED;
  init_promise();
  bool rejected = result == TSV_EXCEPTION;
  if (!rejected && promise_constructor_cell.valid)
    return TSV_UNDEFINED;
  tspromise *promise = new_promise(promise_prototype);
  settle(promise, rejected, error);
  return boxed_object(promise);
}

// Advance to the next required await or the end of disposal. Both the
// public AsyncDisposableStack and lexical cleanup use this same state.
static tsv advance_disposal(tsasync_disposal *state, bool rejected, tsv input) {
  if (rejected)
    record_disposal_error(state, input);
  while (state->resources) {
    tsdisposable_resource *resource = state->resources;
    if (resource->mode == DISPOSER_SYNC_SCOPE && state->needs_await &&
        !state->awaited) {
      state->needs_await = false;
      return TSV_UNDEFINED;
    }
    if (resource->method == TSV_UNDEFINED) {
      state->resources = resource->previous;
      state->needs_await = true;
      continue;
    }

    tsv value = call_disposer(resource);
    tsdisposer_mode mode = resource->mode;
    state->resources = resource->previous;
    if (mode == DISPOSER_SYNC_FALLBACK)
      value = fallback_awaitable(value);
    if (mode == DISPOSER_SYNC_SCOPE) {
      if (value != TSV_EXCEPTION)
        continue;
    } else if (value != TSV_EXCEPTION) {
      tsheap_roots awaitable;
      tsllvm_rt_heap_push_roots(&awaitable, &value, 1, HEAP_ROOT_BOXED);
      value = tsllvm_rt_await_prepare(value);
      tsllvm_rt_heap_pop_roots(&awaitable);
      state->awaited = true;
      if (value != TSV_EXCEPTION)
        return value;
    }
    record_disposal_error(state, tsllvm_rt_take_exception());
  }
  if (state->needs_await && !state->awaited) {
    state->awaited = true;
    return TSV_UNDEFINED;
  }
  return TSV_HOLE;
}

static void resume_disposal(void *target, bool rejected, tsv value) {
  tsasync_disposal *state = target;
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, &state, 1, HEAP_ROOT_RAW);
  tsv next = advance_disposal(state, rejected, value);
  if (next != TSV_HOLE) {
    subscribe_await(next, DELIVER_MANAGED, resume_disposal, state);
  } else {
    bool failed = state->error != TSV_HOLE;
    settle(state->promise, failed, failed ? state->error : TSV_UNDEFINED);
  }
  tsllvm_rt_heap_pop_roots(&roots);
}

tsasync_disposal *
tsllvm_rt_disposal_scope_begin_async(tsdisposable_resource **storage, tsv error,
                                     uint64_t has_error) {
  return new_async_disposal(storage, NULL, has_error ? error : TSV_HOLE);
}

tsv tsllvm_rt_disposal_scope_advance(tsasync_disposal *state, uint64_t kind,
                                     tsv value) {
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, &state, 1, HEAP_ROOT_RAW);
  tsv result = advance_disposal(state, kind == 2, value);
  tsllvm_rt_heap_pop_roots(&roots);
  if (result == TSV_HOLE && state->failed) {
    tsllvm_rt_raise(state->error);
    return TSV_EXCEPTION;
  }
  return result;
}

tsv tsllvm_rt_disposal_scope_done(tsv value) {
  return from_bool(value == TSV_HOLE);
}

static void init_async_disposable_stack(void);
static tsv make_AsyncDisposableStack(tsv prototype);

PROMISE_NATIVE(async_disposable_stack_call) {
  return type_error("Constructor AsyncDisposableStack requires 'new'");
}

PROMISE_NATIVE(async_disposable_stack_construct) {
  tsv prototype = prototype_from_constructor(
      new_target, offsetof(tsrealm, state_async_disposable_stack_prototype),
      &primary_async_disposable_stack_prototype, init_async_disposable_stack);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  return boxed_object(
      disposable_stack_new_kind(prototype, TSV_HEAP_ASYNC_DISPOSABLE_STACK));
}

static tsv add_async_disposable(tsdisposable_resource **resources, tsv value,
                                const bool *disposed) {
  tsv method = TSV_UNDEFINED;
  tsdisposer_mode mode = DISPOSER_RECEIVER;
  if (!nullish(value)) {
    if (!is_object(value))
      return type_error("An object is expected with `using` declarations");
    method = get_property(value, well_known_asyncDispose());
    if (nullish(method)) {
      method = sync_dispose_method(value);
      mode = DISPOSER_SYNC_FALLBACK;
    } else if (method != TSV_EXCEPTION && !is_function(method)) {
      return type_error("Symbol(Symbol.asyncDispose) is not a function");
    }
    if (method == TSV_EXCEPTION)
      return method;
  }
  if (!disposed || !*disposed)
    add_disposable_resource(resources, value, method, mode);
  return value;
}

tsv tsllvm_rt_disposal_scope_add_async(tsdisposable_resource **storage,
                                       tsv value) {
  return add_async_disposable(storage, value, NULL);
}

PROMISE_NATIVE(async_disposable_stack_use) {
  tsdisposable_stack *stack =
      require_disposable_stack(receiver, TSV_HEAP_ASYNC_DISPOSABLE_STACK,
                               "AsyncDisposableStack.prototype.use", true);
  return stack ? add_async_disposable(&stack->resources,
                                      tsllvm_rt_arg(args, count, 0),
                                      &stack->disposed)
               : TSV_EXCEPTION;
}

PROMISE_NATIVE(async_disposable_stack_dispose) {
  init_promise();
  tspromise *promise = new_promise(promise_prototype);
  if (!has_object_kind(receiver, TSV_HEAP_ASYNC_DISPOSABLE_STACK)) {
    type_error("Receiver is not an AsyncDisposableStack");
    settle(promise, true, tsllvm_rt_take_exception());
    return boxed_object(promise);
  }
  tsdisposable_stack *stack = (tsdisposable_stack *)as_object(receiver);
  if (stack->disposed) {
    settle(promise, false, TSV_UNDEFINED);
    return boxed_object(promise);
  }
  stack->disposed = true;
  tsasync_disposal *state =
      new_async_disposal(&stack->resources, promise, TSV_HOLE);
  resume_disposal(state, false, TSV_UNDEFINED);
  return boxed_object(promise);
}

PROMISE_NATIVE(async_disposable_stack_adopt) {
  tsdisposable_stack *stack =
      require_disposable_stack(receiver, TSV_HEAP_ASYNC_DISPOSABLE_STACK,
                               "AsyncDisposableStack.prototype.adopt", true);
  return stack ? disposable_callback(stack, tsllvm_rt_arg(args, count, 0),
                                     tsllvm_rt_arg(args, count, 1),
                                     DISPOSER_ARGUMENT)
               : TSV_EXCEPTION;
}

PROMISE_NATIVE(async_disposable_stack_defer) {
  tsdisposable_stack *stack =
      require_disposable_stack(receiver, TSV_HEAP_ASYNC_DISPOSABLE_STACK,
                               "AsyncDisposableStack.prototype.defer", true);
  return stack ? disposable_callback(stack, TSV_UNDEFINED,
                                     tsllvm_rt_arg(args, count, 0),
                                     DISPOSER_RECEIVER)
               : TSV_EXCEPTION;
}

PROMISE_NATIVE(async_disposable_stack_move) {
  tsdisposable_stack *stack =
      require_disposable_stack(receiver, TSV_HEAP_ASYNC_DISPOSABLE_STACK,
                               "AsyncDisposableStack.prototype.move", true);
  return stack ? move_disposable_stack(stack, async_disposable_stack_prototype)
               : TSV_EXCEPTION;
}

PROMISE_NATIVE(async_disposable_stack_disposed) {
  tsdisposable_stack *stack = require_disposable_stack(
      receiver, TSV_HEAP_ASYNC_DISPOSABLE_STACK,
      "get AsyncDisposableStack.prototype.disposed", false);
  return stack ? from_bool(stack->disposed) : TSV_EXCEPTION;
}

static void init_async_disposable_stack(void) {
  if (async_disposable_stack_constructor)
    return;
  init_intrinsics();
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  async_disposable_stack_prototype = prototype;
  async_disposable_stack_constructor = make_AsyncDisposableStack(prototype);
#define ASYNC_DISPOSABLE_METHOD(name, arity, entry)                            \
  install_builtin_method(prototype, #name, entry, arity);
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
#undef ASYNC_DISPOSABLE_METHOD
  builtin_getter(prototype, ascii("disposed"), async_disposable_stack_disposed,
                 "get disposed");
  define(as_object(prototype), well_known_asyncDispose(),
         get_property(prototype, ascii("disposeAsync")),
         WRITABLE | CONFIGURABLE);
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("AsyncDisposableStack")), CONFIGURABLE);
}
