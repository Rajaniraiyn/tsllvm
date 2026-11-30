// The same compiled resume ABI drives synchronous generators and async code.
typedef struct {
  tsresume resume;
  tspromise *result;
  tsresume_frame frame;
} tsasync_frame;

tsresume_frame *tsllvm_rt_async_frame(tsresume resume, uint64_t slots,
                                      const uint8_t *edges) {
  size_t bytes = frame_slot_bytes(slots, sizeof(tsasync_frame));
  // The active continuation owns this frame until async_resume completes it.
  tsasync_frame *owner = xrealloc(NULL, sizeof *owner + bytes);
  *owner = (tsasync_frame){.resume = resume, .frame.realm = capture_realm()};
  frame_init_slots(&owner->frame, edges, bytes);
  return &owner->frame;
}

static void async_resume(void *target, bool rejected, tsv value) {
  tsasync_frame *owner = target;
  int64_t state = owner->frame.state;
  if (state < 0)
    abort();
  owner->frame.state = FRAME_RUNNING;
  tsv result = resume_in_realm(owner->resume, &owner->frame, state,
                               rejected ? RESUME_THROW : RESUME_NEXT, value);
  if (owner->frame.state == FRAME_RUNNING) {
    owner->frame.state = FRAME_COMPLETED;
    if (result == TSV_EXCEPTION)
      settle(owner->result, true, tsllvm_rt_take_exception());
    else
      resolve_promise(owner->result, result);
    free(owner);
  }
}

tsv tsllvm_rt_async_run(tsresume_frame *frame) {
  tsasync_frame *owner =
      (tsasync_frame *)((char *)frame - offsetof(tsasync_frame, frame));
  init_promise();
  tspromise *result = new_promise(promise_prototype);
  owner->result = result;
  async_resume(owner, false, TSV_UNDEFINED);
  return boxed_object(result);
}

tsv tsllvm_rt_async_park(tsresume_frame *frame, tsv value, uint64_t state) {
  frame->state = state;
  tsasync_frame *owner =
      (tsasync_frame *)((char *)frame - offsetof(tsasync_frame, frame));
  subscribe_await(value, DELIVER_ASYNC_FRAME, async_resume, owner);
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
