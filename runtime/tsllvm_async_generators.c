// Async-generator requests have per-call Promises and a single active frame.
typedef struct tsasync_request {
  struct tsasync_request *next;
  tspromise *promise;
  tsv value;
  unsigned kind;
} tsasync_request;

typedef struct {
  tsobject object;
  tsresume resume;
  tsasync_request *first, *last;
  bool executing, awaiting, draining;
  tsresume_frame frame;
} tsasync_generator;

static tsv async_generator_prototype, async_generator_function_prototype,
    async_iterator_prototype, async_generator_function_constructor;
static tsv make_async_generator_function_constructor(tsv prototype);

static tsasync_generator *generator_from_frame(tsresume_frame *frame) {
  return (tsasync_generator *)((char *)frame -
                               offsetof(tsasync_generator, frame));
}

static void complete_request(tsasync_generator *generator, bool rejected,
                             tsv value, bool done) {
  tsasync_request *request = generator->first;
  generator->first = request->next;
  if (!generator->first)
    generator->last = NULL;
  if (rejected)
    settle(request->promise, true, value);
  else
    resolve_promise(request->promise, iterator_result(value, done));
  free(request);
}

static void drain_generator(tsasync_generator *);

static void generator_return_delivery(void *target, bool rejected, tsv value) {
  tsasync_generator *generator = target;
  complete_request(generator, rejected, value, true);
  drain_generator(generator);
}

static void drain_generator(tsasync_generator *generator) {
  while (generator->first) {
    tsasync_request *request = generator->first;
    if (request->kind == RESUME_RETURN) {
      tsv awaitable = tsllvm_rt_await_prepare(request->value);
      if (awaitable != TSV_EXCEPTION) {
        subscribe_await(awaitable, generator_return_delivery, generator);
        return;
      }
      complete_request(generator, true, tsllvm_rt_take_exception(), true);
    } else {
      bool rejected = request->kind == RESUME_THROW;
      complete_request(generator, rejected,
                       rejected ? request->value : TSV_UNDEFINED, true);
    }
  }
  generator->draining = false;
}

static void run_async_generator(tsasync_generator *generator, unsigned kind,
                                tsv value) {
  do {
    int64_t state = generator->frame.state;
    if (state < 0)
      abort();
    generator->frame.state = FRAME_RUNNING;
    generator->executing = true;
    tsv result = generator->resume(&generator->frame, state, kind, value);
    if (generator->awaiting)
      return;
    if (generator->frame.state == FRAME_RUNNING) {
      generator->frame.state = FRAME_COMPLETED;
      generator->executing = false;
      generator->draining = true;
      bool rejected = result == TSV_EXCEPTION;
      complete_request(generator, rejected,
                       rejected ? tsllvm_rt_take_exception() : result, true);
      drain_generator(generator);
      return;
    }
    complete_request(generator, false, result, false);
    if (!generator->first) {
      generator->executing = false;
      return;
    }
    kind = generator->first->kind;
    value = generator->first->value;
  } while (true);
}

static void async_generator_delivery(void *target, bool rejected, tsv value) {
  tsasync_generator *generator = target;
  generator->awaiting = false;
  run_async_generator(generator, rejected ? RESUME_THROW : RESUME_NEXT, value);
}

tsv tsllvm_rt_async_generator_park(tsresume_frame *frame, tsv value,
                                   uint64_t state) {
  frame->state = state;
  tsasync_generator *generator = generator_from_frame(frame);
  generator->awaiting = true;
  subscribe_await(value, async_generator_delivery, generator);
  return TSV_UNDEFINED;
}

static tsv request_async_generator(tsv receiver, unsigned kind, tsv value) {
  init_promise();
  tspromise *result = new_promise(promise_prototype);
  if (!is_plain_object(receiver) ||
      as_object(receiver)->header.kind != TSV_HEAP_ASYNC_GENERATOR) {
    const char *method = kind == RESUME_NEXT    ? "next"
                         : kind == RESUME_THROW ? "throw"
                                                : "return";
    PROPERTY_ERROR(ascii("Method [AsyncGenerator].prototype."), ascii(method),
                   ascii(" called on incompatible receiver "),
                   diagnostic_value(receiver));
    settle(result, true, tsllvm_rt_take_exception());
    return boxed_object(result);
  }
  tsasync_generator *generator = (tsasync_generator *)as_object(receiver);
  tsasync_request *request = xrealloc(NULL, sizeof *request);
  *request = (tsasync_request){.promise = result, .kind = kind, .value = value};
  if (generator->last)
    generator->last->next = request;
  else
    generator->first = request;
  generator->last = request;
  if (!generator->executing && !generator->draining) {
    if (generator->frame.state == FRAME_COMPLETED ||
        (generator->frame.state == 0 && kind != RESUME_NEXT)) {
      generator->frame.state = FRAME_COMPLETED;
      generator->draining = true;
      drain_generator(generator);
    } else {
      run_async_generator(generator, kind, value);
    }
  }
  return boxed_object(result);
}

PROMISE_NATIVE(async_generator_next) {
  return request_async_generator(receiver, RESUME_NEXT,
                                 tsllvm_rt_arg(args, count, 0));
}
PROMISE_NATIVE(async_generator_return) {
  return request_async_generator(receiver, RESUME_RETURN,
                                 tsllvm_rt_arg(args, count, 0));
}
PROMISE_NATIVE(async_generator_throw) {
  return request_async_generator(receiver, RESUME_THROW,
                                 tsllvm_rt_arg(args, count, 0));
}
PROMISE_NATIVE(async_iterator_identity) { return receiver; }

static void init_async_generator(void) {
  if (async_generator_prototype)
    return;
  init_promise();
  async_iterator_prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  define(as_object(async_iterator_prototype), well_known_asyncIterator(),
         native(async_iterator_identity, "[Symbol.asyncIterator]", 0),
         WRITABLE | CONFIGURABLE);
  async_generator_prototype =
      object_new(async_iterator_prototype, TSV_HEAP_OBJECT);
  async_generator_function_prototype =
      object_new(function_prototype, TSV_HEAP_OBJECT);
  define(as_object(async_generator_function_prototype), key_prototype(),
         async_generator_prototype, CONFIGURABLE);
  define(as_object(async_generator_function_prototype),
         well_known_toStringTag(), from_str(ascii("AsyncGeneratorFunction")),
         CONFIGURABLE);
  async_generator_function_constructor =
      make_async_generator_function_constructor(
          async_generator_function_prototype);
  define(as_object(async_generator_prototype), key_constructor(),
         async_generator_function_prototype, CONFIGURABLE);
  define(as_object(async_generator_prototype), well_known_toStringTag(),
         from_str(ascii("AsyncGenerator")), CONFIGURABLE);
  define(as_object(async_generator_prototype), key_next(),
         native(async_generator_next, "next", 1), WRITABLE | CONFIGURABLE);
  define(as_object(async_generator_prototype), key_return(),
         native(async_generator_return, "return", 1), WRITABLE | CONFIGURABLE);
  define(as_object(async_generator_prototype), ascii("throw"),
         native(async_generator_throw, "throw", 1), WRITABLE | CONFIGURABLE);
}

tsv tsllvm_rt_async_generator_function(tsv function) {
  init_async_generator();
  init_function(function);
  tsobject *object = as_object(function);
  object->properties.prototype = async_generator_function_prototype;
  define(object, key_prototype(),
         object_new(async_generator_prototype, TSV_HEAP_OBJECT), WRITABLE);
  return function;
}

tsv tsllvm_rt_async_generator_create(tsv function, tsresume resume,
                                     uint64_t slots) {
  tsv prototype = get_property(function, key_prototype());
  if (!is_object(prototype))
    prototype = async_generator_prototype;
  tsasync_generator *generator =
      heap_alloc(sizeof *generator + slots * sizeof(uint64_t));
  *generator =
      (tsasync_generator){.object = {.header = {0, 0, TSV_HEAP_ASYNC_GENERATOR},
                                     .properties = {.prototype = prototype}},
                          .resume = resume};
  return boxed_object(generator);
}

tsresume_frame *tsllvm_rt_async_generator_frame_ref(tsv generator) {
  return &((tsasync_generator *)as_object(generator))->frame;
}
