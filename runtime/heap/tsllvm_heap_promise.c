// Pending and ready reactions use the same delivery ownership contract.
static void heap_mark_capability(tsheap_marker *marker,
                                 const tscapability *capability) {
  heap_mark_boxed(marker, capability->promise);
  heap_mark_boxed(marker, capability->resolve);
  heap_mark_boxed(marker, capability->reject);
}

static void heap_mark_async_frame(tsheap_marker *marker,
                                  const tsasync_frame *activation) {
  heap_mark_external(marker, activation->allocation_bytes);
  heap_mark_raw(marker, activation->result);
  heap_mark_frame_slots(marker, &activation->frame);
}

static void heap_mark_reaction(tsheap_marker *marker,
                               const tsreaction *reaction) {
  heap_mark_external(marker, reaction->kind == DELIVER_ASYNC_STACK_FRAME
                                 ? sizeof(tsawait_reaction)
                                 : sizeof *reaction);
  heap_mark_boxed(marker, reaction->value);
  switch (reaction->kind) {
  case DELIVER_THEN: {
    const tsthen *then = reaction->target;
    heap_mark_external(marker, sizeof *then);
    heap_mark_capability(marker, &then->cap);
    heap_mark_boxed(marker, then->fulfilled);
    heap_mark_boxed(marker, then->rejected);
    break;
  }
  case DELIVER_IMPORT:
    heap_mark_job(marker, &((const tsimport_job *)reaction->target)->job);
    break;
  case DELIVER_ASYNC_FRAME:
  case DELIVER_ASYNC_STACK_FRAME:
    heap_mark_async_frame(marker, reaction->target);
    break;
  case DELIVER_MODULE:
    // The module table owns the target and traces its entries separately.
    break;
  case DELIVER_MANAGED:
    heap_mark_raw(marker, reaction->target);
    break;
  case DELIVER_ITERATOR: {
    const tsasync_iterator_delivery *delivery = reaction->target;
    heap_mark_external(marker, sizeof *delivery);
    heap_mark_raw(marker, delivery->result);
    heap_mark_raw(marker, delivery->close);
    break;
  }
  }
}

static void heap_mark_promise(tsheap_marker *marker, const tspromise *promise) {
  heap_mark_properties(marker, &promise->object);
  heap_mark_boxed(marker, promise->value);
  heap_mark_jobs(marker, &promise->reactions);
}
