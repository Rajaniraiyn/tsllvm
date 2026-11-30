// Async iterator records cache next, while close always looks up return anew.
typedef struct {
  tsiterator_record iterator;
  bool synchronous, close_needed;
  unsigned delegate_action;
} tsasync_iterator;

tsasync_iterator *tsllvm_rt_async_iterator_open(tsv source, const char *message,
                                                uint64_t length) {
  if (nullish(source)) {
    property_type_error(source, ascii("Symbol(Symbol.asyncIterator)"),
                        "Cannot read properties of ", " (reading '");
    return NULL;
  }
  init_iterator_intrinsics();
  tsv method = get_property(source, well_known_asyncIterator());
  if (method == TSV_EXCEPTION)
    return NULL;
  bool synchronous = nullish(method);
  if (synchronous)
    method = get_property(source, well_known_iterator());
  if (method == TSV_EXCEPTION)
    return NULL;
  if (!is_function(method)) {
    if (length)
      tsllvm_rt_throw_error("TypeError", 9, message, length);
    else
      array_callback_error(method);
    return NULL;
  }
  tsv iterator = call_js(method, source, NULL, 0);
  if (iterator == TSV_EXCEPTION)
    return NULL;
  if (!is_object(iterator)) {
    type_error(
        synchronous
            ? "Result of the Symbol.iterator method is not an object"
            : "Result of the Symbol.asyncIterator method is not an object");
    return NULL;
  }
  tsv next = get_property(iterator, key_next());
  if (next == TSV_EXCEPTION)
    return NULL;
  tsasync_iterator *record = heap_alloc(sizeof *record);
  *record = (tsasync_iterator){.iterator = {.iterator = iterator, .next = next},
                               .synchronous = synchronous};
  return record;
}

tsv tsllvm_rt_async_iterator_result(tsv result) {
  if (!is_object(result))
    return PROPERTY_ERROR(ascii("Iterator result "), diagnostic_value(result),
                          ascii(" is not an object"));
  return result;
}

static tsv iterator_reject(tspromise *result, tsiterator_record *close) {
  tsv exception = tsllvm_rt_take_exception();
  if (close) {
    iterator_close_throw(close, exception);
    exception = tsllvm_rt_take_exception();
  }
  settle(result, true, exception);
  return boxed_object(result);
}

typedef struct {
  tspromise *result;
  tsiterator_record *close;
  bool done;
} tsasync_iterator_delivery;

static void deliver_iterator_value(void *target, bool rejected, tsv value) {
  tsasync_iterator_delivery *delivery = target;
  if (rejected) {
    tsllvm_rt_raise(value);
    iterator_reject(delivery->result, delivery->close);
  } else {
    resolve_promise(delivery->result, iterator_result(value, delivery->done));
  }
  free(delivery);
}

static tsv async_from_sync(tsasync_iterator *record, tsv inner,
                           tspromise *result, bool close_on_rejection) {
  if (inner == TSV_EXCEPTION ||
      tsllvm_rt_async_iterator_result(inner) == TSV_EXCEPTION)
    return iterator_reject(result, NULL);
  tsv done = get_property(inner, key_done());
  if (done == TSV_EXCEPTION)
    return iterator_reject(result, NULL);
  bool finished = truthy(done);
  tsiterator_record *close =
      !finished && close_on_rejection ? &record->iterator : NULL;
  tsv value = get_property(inner, key_value());
  if (value == TSV_EXCEPTION)
    return iterator_reject(result, NULL);
  tsv awaitable = tsllvm_rt_await_prepare(value);
  if (awaitable == TSV_EXCEPTION)
    return iterator_reject(result, close);
  tsasync_iterator_delivery *delivery = xrealloc(NULL, sizeof *delivery);
  *delivery = (tsasync_iterator_delivery){result, close, finished};
  subscribe_await(awaitable, deliver_iterator_value, delivery);
  return boxed_object(result);
}

static tsv iterator_call(tsv method, tsv receiver, const tsv *args,
                         uint64_t count) {
  if (!is_function(method)) {
    array_callback_error(method);
    return TSV_EXCEPTION;
  }
  return call_js(method, receiver, args, count);
}

tsv tsllvm_rt_async_iterator_next(tsasync_iterator *record) {
  tsv result =
      iterator_call(record->iterator.next, record->iterator.iterator, NULL, 0);
  if (!record->synchronous)
    return result;
  init_promise();
  return async_from_sync(record, result, new_promise(promise_prototype), true);
}

tsv tsllvm_rt_async_iterator_close(tsasync_iterator *record) {
  tsv receiver = record->iterator.iterator;
  tsv method = get_property(receiver, key_return());
  record->close_needed = record->synchronous || !nullish(method);
  if (!record->synchronous) {
    if (method == TSV_EXCEPTION || !record->close_needed)
      return method;
    return iterator_call(method, receiver, NULL, 0);
  }
  init_promise();
  tspromise *promise = new_promise(promise_prototype);
  if (method == TSV_EXCEPTION)
    return iterator_reject(promise, NULL);
  if (nullish(method)) {
    resolve_promise(promise, iterator_result(TSV_UNDEFINED, true));
    return boxed_object(promise);
  }
  tsv result = iterator_call(method, receiver, NULL, 0);
  return async_from_sync(record, result, promise, false);
}

tsv tsllvm_rt_async_iterator_close_needed(tsasync_iterator *record) {
  return from_bool(record->close_needed);
}

// A missing method on a native async iterator is handled in the compiled
// completion CFG. The sync adapter always has both wrapper methods.
enum { DELEGATE_CALL, DELEGATE_RETURN, DELEGATE_CLOSE };

tsv tsllvm_rt_async_delegate(tsasync_iterator *record, uint64_t kind,
                             tsv value) {
  tsv receiver = record->iterator.iterator;
  tsv method =
      kind == RESUME_NEXT
          ? record->iterator.next
          : get_property(receiver,
                         kind == RESUME_RETURN ? key_return() : ascii("throw"));
  record->delegate_action = DELEGATE_CALL;
  if (!record->synchronous) {
    if (method == TSV_EXCEPTION)
      return method;
    if (kind != RESUME_NEXT && nullish(method)) {
      record->delegate_action =
          kind == RESUME_RETURN ? DELEGATE_RETURN : DELEGATE_CLOSE;
      return TSV_UNDEFINED;
    }
    return iterator_call(method, receiver, &value, 1);
  }

  init_promise();
  tspromise *promise = new_promise(promise_prototype);
  if (method == TSV_EXCEPTION)
    return iterator_reject(promise, NULL);
  if (kind != RESUME_NEXT && nullish(method)) {
    if (kind == RESUME_RETURN) {
      resolve_promise(promise, iterator_result(value, true));
      return boxed_object(promise);
    }
    if (iterator_close(&record->iterator) != TSV_EXCEPTION)
      type_error("The iterator does not provide a 'throw' method.");
    return iterator_reject(promise, NULL);
  }
  tsv result = iterator_call(method, receiver, &value, 1);
  return async_from_sync(record, result, promise, kind != RESUME_RETURN);
}

uint64_t tsllvm_rt_async_delegate_action(tsasync_iterator *record) {
  return record->delegate_action;
}
