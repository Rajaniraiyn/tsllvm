// An async function frame owns the result capability until completion.
typedef struct {
  tspromise *result;
  size_t allocation_bytes;
  tsresume_frame frame;
} tsasync_frame;

// The dispatcher owns this external frame after taking its reaction.
static _Thread_local tsasync_frame *active_await_frame;

static tspromise *active_async_stack_result(void) {
  return active_await_frame ? active_await_frame->result : NULL;
}

static const uint8_t *next_async_stack_site(tspromise **result) {
  const tspromise *promise = *result;
  if (!promise || promise->state != PROMISE_PENDING ||
      !promise->reactions.first ||
      promise->reactions.first != promise->reactions.last)
    return NULL;
  const tsreaction *reaction = (const tsreaction *)promise->reactions.first;
  if (reaction->kind != DELIVER_ASYNC_STACK_FRAME)
    return NULL;
  const tsasync_frame *parent = reaction->target;
  *result = parent->result;
  return ((const tsawait_reaction *)reaction)->site;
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
  bool completed =
      frame_resume(&owner->frame, rejected ? RESUME_THROW : RESUME_NEXT, value,
                   &result, from_dispatcher);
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

tsv tsllvm_rt_async_park_at(tsresume_frame *frame, tsv value, uint64_t state,
                            const uint8_t *site) {
  frame->state = state;
  tsasync_frame *owner =
      (tsasync_frame *)((char *)frame - offsetof(tsasync_frame, frame));
  tsreaction *reaction = subscribe_await(value, DELIVER_ASYNC_STACK_FRAME,
                                         async_resume_delivery, owner);
  ((tsawait_reaction *)reaction)->site = site;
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
