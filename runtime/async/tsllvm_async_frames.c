// An async function frame owns the result capability until completion.
typedef struct {
  tspromise *result;
  size_t allocation_bytes;
  tsresume_frame frame;
} tsasync_frame;

// Only the dispatcher can certify the native caller of a resumed await.
// Match the owner so a synchronous async prefix nested inside that resume
// cannot collect on the strength of its caller's certificate.
static _Thread_local tsasync_frame *active_await_frame;

int32_t tsllvm_rt_heap_resume_poll_due(const tsresume_frame *frame) {
  return active_await_frame && &active_await_frame->frame == frame &&
         tsllvm_rt_heap_poll_due();
}

tsresume_frame *tsllvm_rt_async_frame(tsresume resume, uint64_t slots,
                                      const uint8_t *edges) {
  size_t bytes = frame_slot_bytes(slots, sizeof(tsasync_frame));
  // The active continuation owns this frame until async_resume completes it.
  size_t allocation_bytes = sizeof(tsasync_frame) + bytes;
  tsasync_frame *owner = heap_alloc_external(allocation_bytes);
  *owner = (tsasync_frame){.allocation_bytes = allocation_bytes};
  frame_init(&owner->frame, resume, edges, bytes);
  return &owner->frame;
}

static void async_resume(tsasync_frame *owner, bool rejected, tsv value,
                         bool from_dispatcher) {
  tsasync_frame *previous = active_await_frame;
  if (from_dispatcher)
    active_await_frame = owner;
  tsv result;
  bool completed = frame_resume(
      &owner->frame, rejected ? RESUME_THROW : RESUME_NEXT, value, &result);
  active_await_frame = previous;
  if (completed) {
    if (result == TSV_EXCEPTION)
      settle(owner->result, true, tsllvm_rt_take_exception());
    else
      resolve_promise(owner->result, result);
    free(owner);
  }
}

static void async_resume_delivery(void *target, bool rejected, tsv value) {
  async_resume(target, rejected, value, true);
}

tsv tsllvm_rt_async_run(tsresume_frame *frame) {
  tsasync_frame *owner =
      (tsasync_frame *)((char *)frame - offsetof(tsasync_frame, frame));
  init_promise();
  tspromise *result = new_promise(promise_prototype);
  owner->result = result;
  async_resume(owner, false, TSV_UNDEFINED, false);
  return boxed_object(result);
}

tsv tsllvm_rt_async_park(tsresume_frame *frame, tsv value, uint64_t state) {
  frame->state = state;
  tsasync_frame *owner =
      (tsasync_frame *)((char *)frame - offsetof(tsasync_frame, frame));
  subscribe_await(value, DELIVER_ASYNC_FRAME, async_resume_delivery, owner);
  return TSV_UNDEFINED;
}

static tsv make_async_function_constructor(tsv prototype);

static void init_async_function(void) {
  if (async_function_prototype)
    return;
  init_intrinsics();
  async_function_prototype = object_new(function_prototype, TSV_HEAP_OBJECT);
  define(as_object(async_function_prototype), well_known_toStringTag(),
         from_str(ascii("AsyncFunction")), CONFIGURABLE);
  async_function_constructor =
      make_async_function_constructor(async_function_prototype);
}

tsv tsllvm_rt_async_function(tsv function) {
  init_async_function();
  init_function(function);
  as_object(function)->properties.prototype = async_function_prototype;
  return function;
}
