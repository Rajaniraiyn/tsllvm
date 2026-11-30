static tsv async_iterator_prototype;

PROMISE_NATIVE(async_iterator_identity) { return receiver; }

static void async_dispose_delivery(void *target, bool rejected, tsv value) {
  settle(target, rejected, rejected ? value : TSV_UNDEFINED);
}

PROMISE_NATIVE(async_iterator_dispose) {
  tspromise *promise = new_promise(promise_prototype);
  uint64_t cache = 0;
  tsv method = tsllvm_rt_object_get(receiver, from_key(key_return()), &cache);
  if (method == TSV_EXCEPTION)
    goto reject;
  if (nullish(method)) {
    settle(promise, false, TSV_UNDEFINED);
    return boxed_object(promise);
  }
  if (!is_function(method)) {
    PROPERTY_ERROR(ascii("'"), diagnostic_value(method),
                   ascii("' returned for property 'return' of object '"),
                   diagnostic_value(receiver), ascii("' is not a function"));
    goto reject;
  }
  // The pinned Node oracle passes one explicit undefined.
  tsv argument = TSV_UNDEFINED;
  tsv result = call_js(method, receiver, &argument, 1);
  if (result == TSV_EXCEPTION)
    goto reject;
  tsv awaitable = tsllvm_rt_await_prepare(result);
  if (awaitable == TSV_EXCEPTION)
    goto reject;
  subscribe_await(awaitable, async_dispose_delivery, promise);
  return boxed_object(promise);

reject:
  settle(promise, true, tsllvm_rt_take_exception());
  return boxed_object(promise);
}

static void init_async_iterator_prototype(void) {
  if (async_iterator_prototype)
    return;
  init_promise();
  async_iterator_prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  define(as_object(async_iterator_prototype), well_known_asyncIterator(),
         native(async_iterator_identity, "[Symbol.asyncIterator]", 0),
         WRITABLE | CONFIGURABLE);
  define(as_object(async_iterator_prototype), well_known_asyncDispose(),
         native(async_iterator_dispose, "[Symbol.asyncDispose]", 0),
         WRITABLE | CONFIGURABLE);
}
