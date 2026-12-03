// Array.fromAsync resumes through the native Promise reaction queue.
typedef enum {
  FROM_ASYNC_STEP,
  FROM_ASYNC_VALUE,
  FROM_ASYNC_MAPPED,
  FROM_ASYNC_CLOSE,
} tsarray_from_async_phase;

typedef struct {
  tspromise *promise;
  tsasync_iterator *iterator;
  tsv source, target, mapper, this_arg, error;
  uint64_t index, length;
  tsarray_from_async_phase phase;
} tsarray_from_async;

static void resume_array_from_async(void *target, bool rejected, tsv value);

static bool array_from_async_await(tsarray_from_async *state, tsv value,
                                   tsarray_from_async_phase phase) {
  if (value == TSV_EXCEPTION)
    return false;
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, &value, 1, HEAP_ROOT_BOXED);
  tsv awaitable = tsllvm_rt_await_prepare(value);
  tsllvm_rt_heap_pop_roots(&roots);
  if (awaitable == TSV_EXCEPTION)
    return false;
  state->phase = phase;
  subscribe_await(awaitable, DELIVER_MANAGED, resume_array_from_async, state);
  return true;
}

static void array_from_async_fail(tsarray_from_async *state, tsv error,
                                  bool close) {
  if (close && state->iterator) {
    state->error = error;
    tsv result = tsllvm_rt_async_iterator_close(state->iterator);
    if (result != TSV_EXCEPTION && state->iterator->close_needed &&
        array_from_async_await(state, result, FROM_ASYNC_CLOSE))
      return;
    tsllvm_rt_take_exception();
  }
  settle(state->promise, true, error);
}

static void array_from_async_finish(tsarray_from_async *state) {
  if (put_length(state->target, state->index))
    resolve_promise(state->promise, state->target);
  else
    array_from_async_fail(state, tsllvm_rt_take_exception(), false);
}

static void array_from_async_next(tsarray_from_async *state) {
  if (!state->iterator && state->index == state->length) {
    array_from_async_finish(state);
    return;
  }
  if (state->index == MAX_SAFE_LENGTH) {
    type_error("Array.fromAsync iterator exceeded the maximum safe integer");
    array_from_async_fail(state, tsllvm_rt_take_exception(), true);
    return;
  }
  tsv next = state->iterator ? tsllvm_rt_async_iterator_next(state->iterator)
                             : indexed_get(state->source, state->index, false);
  if (!array_from_async_await(
          state, next, state->iterator ? FROM_ASYNC_STEP : FROM_ASYNC_VALUE))
    array_from_async_fail(state, tsllvm_rt_take_exception(), false);
}

static void array_from_async_store(tsarray_from_async *state, tsv value) {
  if (!create_index_data_property(state->target, state->index, value)) {
    array_from_async_fail(state, tsllvm_rt_take_exception(), true);
    return;
  }
  state->index++;
  array_from_async_next(state);
}

static void array_from_async_map(tsarray_from_async *state, tsv value) {
  if (state->mapper == TSV_UNDEFINED) {
    array_from_async_store(state, value);
    return;
  }
  tsv args[] = {value, from_d((double)state->index)};
  tsv mapped =
      enter_callable(state->mapper, state->this_arg, args, 2, TSV_UNDEFINED);
  if (!array_from_async_await(state, mapped, FROM_ASYNC_MAPPED))
    array_from_async_fail(state, tsllvm_rt_take_exception(), true);
}

static void array_from_async_step(tsarray_from_async *state, tsv result) {
  if (iterator_require_result(result) != TSV_EXCEPTION) {
    tsv done = get_property(result, key_done());
    if (done != TSV_EXCEPTION) {
      if (truthy(done)) {
        array_from_async_finish(state);
        return;
      }
      tsv value = get_property(result, key_value());
      if (value != TSV_EXCEPTION) {
        tsheap_roots roots;
        tsllvm_rt_heap_push_roots(&roots, &value, 1, HEAP_ROOT_BOXED);
        array_from_async_map(state, value);
        tsllvm_rt_heap_pop_roots(&roots);
        return;
      }
    }
  }
  array_from_async_fail(state, tsllvm_rt_take_exception(), false);
}

static void resume_array_from_async(void *target, bool rejected, tsv value) {
  tsarray_from_async *state = target;
  tsheap_roots state_root, value_root;
  tsllvm_rt_heap_push_roots(&state_root, &state, 1, HEAP_ROOT_RAW);
  tsllvm_rt_heap_push_roots(&value_root, &value, 1, HEAP_ROOT_BOXED);
  if (state->phase == FROM_ASYNC_CLOSE)
    settle(state->promise, true, state->error);
  else if (rejected)
    array_from_async_fail(state, value, state->phase == FROM_ASYNC_MAPPED);
  else if (state->phase == FROM_ASYNC_STEP)
    array_from_async_step(state, value);
  else if (state->phase == FROM_ASYNC_VALUE)
    array_from_async_map(state, value);
  else
    array_from_async_store(state, value);
  tsllvm_rt_heap_pop_roots(&value_root);
  tsllvm_rt_heap_pop_roots(&state_root);
}

static bool start_array_from_async(tsarray_from_async *state, tsv receiver) {
  if (state->mapper != TSV_UNDEFINED && !is_function(state->mapper)) {
    array_callback_error(state->mapper);
    return false;
  }
  tsv source = state->source;
  if (nullish(source)) {
    property_type_error(source, ascii("Symbol(Symbol.asyncIterator)"),
                        "Cannot read properties of ", " (reading '");
    return false;
  }
  tsv method = get_property(source, well_known_asyncIterator());
  bool synchronous = nullish(method);
  if (synchronous)
    method = get_property(source, well_known_iterator());
  if (method == TSV_EXCEPTION)
    return false;
  if (!nullish(method)) {
    if (!is_function(method)) {
      type_error(
          synchronous
              ? "Array.fromAsync requires that the property of the first "
                "argument, items[Symbol.iterator], when exists, be a function"
              : "Array.fromAsync requires that the property of the first "
                "argument, items[Symbol.asyncIterator], when exists, be a "
                "function");
      return false;
    }
    state->iterator = async_iterator_from_method(
        source, method, synchronous,
        "Result of the Symbol.iterator method is not an object");
    if (!state->iterator)
      return false;
  } else {
    state->source = to_object(source);
    if (state->source == TSV_EXCEPTION ||
        !array_length_of(state->source, &state->length, NULL))
      return false;
  }
  state->target =
      array_form_result(receiver, state->length, state->iterator != NULL);
  return state->target != TSV_EXCEPTION;
}

static tsv array_from_async(tsv self, tsv receiver, const tsv *args, uint64_t n,
                            tsv new_target) {
  (void)self;
  (void)new_target;
  if (!RT_LINKED(TSLLVM_LINK_ARRAY_FROM_ASYNC))
    return TSV_UNDEFINED;
  activate_dynamic_dispatcher();
  init_promise();
  tsarray_from_async *state =
      heap_alloc_layout(sizeof *state, HEAP_ARRAY_FROM_ASYNC);
  *state = (tsarray_from_async){.promise = new_promise(promise_prototype),
                                .source = array_argument(args, n, 0),
                                .target = TSV_UNDEFINED,
                                .mapper = array_argument(args, n, 1),
                                .this_arg = array_argument(args, n, 2),
                                .error = TSV_UNDEFINED};
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, &state, 1, HEAP_ROOT_RAW);
  if (start_array_from_async(state, receiver))
    array_from_async_next(state);
  else
    array_from_async_fail(state, tsllvm_rt_take_exception(), false);
  tsllvm_rt_heap_pop_roots(&roots);
  return boxed_object(state->promise);
}
