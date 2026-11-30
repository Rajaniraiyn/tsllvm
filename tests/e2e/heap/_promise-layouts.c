#define main tsllvm_runtime_main
#include "../../../runtime/tsllvm_rt.c"
#undef main

void tsjs_main(void) {}

static tsv resume(tsresume_frame *frame, uint64_t state, uint64_t kind,
                  tsv input) {
  assert(state == 1 && kind == RESUME_NEXT && input == TSV_TRUE);
  return tsllvm_rt_frame_load(frame, 0);
}

int main(void) {
  static const uint8_t edges[] = {TSLLVM_EDGE_BOXED, TSLLVM_FRAME_EDGE_END};
  tspromise *pending = new_promise(TSV_NULL);
  tspromise *result = new_promise(TSV_NULL);
  tsresume_frame *frame = tsllvm_rt_async_frame(resume, 1, edges);
  tsasync_frame *activation =
      (tsasync_frame *)((char *)frame - offsetof(tsasync_frame, frame));
  activation->result = result;
  tsllvm_rt_frame_store(frame, 0, from_str(ascii("suspended spill")));
  tsllvm_rt_async_park(frame, boxed_object(pending), 1);

  tsv root = boxed_object(pending);
  tsheap_roots range;
  tsllvm_rt_heap_push_roots(&range, &root, 1, HEAP_ROOT_BOXED);
  assert(tsllvm_rt_heap_collect_explicit());
  tsllvm_rt_heap_pop_roots(&range);
  settle(pending, false, TSV_TRUE);
  assert(tsllvm_rt_heap_collect_explicit());
  drain_jobs(&microtasks);
  assert(result->state == PROMISE_FULFILLED);
  assert(str_eq(as_str(result->value), ascii("suspended spill")));
  puts("parked and ready reactions retain the result and spills");

  tspromise *cycle = new_promise(TSV_NULL);
  tsthen *then = xrealloc(NULL, sizeof *then);
  *then = (tsthen){.cap.promise = boxed_object(cycle)};
  subscribe(cycle, DELIVER_THEN, then_delivery, then);
  assert(tsllvm_rt_heap_collect_explicit());
  assert(!heap_pages);
  puts("an unreachable pending cycle releases its reaction");

  tsllvm_rt_module_allocate(1);
  tsesm *module = &module_records[0];
  module->status = MODULE_ASYNC;
  module->evaluation = new_promise(TSV_NULL);
  module->body_promise = new_promise(TSV_NULL);
  subscribe(module->body_promise, DELIVER_MODULE, esm_deliver, module);
  assert(tsllvm_rt_heap_collect_explicit());
  settle(module->body_promise, false, TSV_UNDEFINED);
  assert(tsllvm_rt_heap_collect_explicit());
  drain_jobs(&microtasks);
  assert(module->body_promise == NULL);
  assert(module->status == MODULE_EVALUATED);
  assert(module->evaluation->state == PROMISE_FULFILLED);
  puts("module roots retain a pending body through delivery");
}
