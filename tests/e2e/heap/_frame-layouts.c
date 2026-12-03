#include "_runtime-probe.h"

void tsjs_main(void) {}

static bool allocated(const tsheap_index *index, uintptr_t address) {
  return heap_lookup(index, address).page != NULL;
}

static void check_disposal_roots(void) {
  tsdisposable_stack *stack = disposable_stack_new(TSV_UNDEFINED);
  tsdisposable_resource **scope = tsllvm_rt_disposal_scope_open(NULL);
  tsstr *held = ascii("resource");
  tsstr *cleanup = ascii("cleanup");
  tsv callback =
      tsllvm_rt_closure(NULL, TSV_UNDEFINED, from_str(cleanup), 0, 0, 0);
  add_disposable_resource(&stack->resources, from_str(held), callback, true);
  add_disposable_resource(scope, from_str(held), callback, false);

  uintptr_t value = (uintptr_t)held, method = (uintptr_t)cleanup;
  uintptr_t owners[] = {(uintptr_t)stack, (uintptr_t)scope};
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, owners, 2, HEAP_ROOT_RAW);
  assert(tsllvm_rt_heap_collect_explicit());
  tsheap_index index = heap_index();
  assert(allocated(&index, value) && allocated(&index, method));
  free(index.pages);

  owners[0] = 0;
  assert(tsllvm_rt_heap_collect_explicit());
  index = heap_index();
  assert(allocated(&index, value) && allocated(&index, method));
  free(index.pages);
  tsllvm_rt_heap_pop_roots(&roots);

  assert(tsllvm_rt_heap_collect_explicit());
  index = heap_index();
  assert(!allocated(&index, value) && !allocated(&index, method));
  free(index.pages);
  puts("disposal owners retain their resources until they become unreachable");
}

static tsv park_generator(tsresume_frame *frame, uint64_t state, uint64_t kind,
                          tsv value) {
  (void)kind;
  return state ? value : tsllvm_rt_async_generator_park(frame, value, 1);
}

static void check_async_generator_requests(void) {
  init_promise();
  tspromise *gate = new_promise(promise_prototype);
  tsv closure = tsllvm_rt_closure(NULL, TSV_UNDEFINED, TSV_UNDEFINED, 0, 0, 0);
  tsv owner =
      tsllvm_rt_async_generator_create(closure, park_generator, 0, NULL);
  tsv held[] = {owner, boxed_object(gate)};
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, held, 2, HEAP_ROOT_BOXED);
  request_async_generator(owner, RESUME_NEXT, held[1]);
  tsstr *payload = ascii("queued value");
  uintptr_t payload_address = (uintptr_t)payload;
  tsv reply = request_async_generator(owner, RESUME_NEXT, from_str(payload));
  uintptr_t reply_address = (uintptr_t)as_promise(reply);

  tsheap_trace_stats stats;
  assert(heap_collect_published(&stats));
  assert(stats.external_bytes ==
         sizeof(tsreaction) + 2 * sizeof(tsasync_request));
  tsheap_index index = heap_index();
  assert(allocated(&index, payload_address) &&
         allocated(&index, reply_address));
  free(index.pages);

  tsllvm_rt_heap_pop_roots(&roots);
  assert(heap_collect_published(&stats));
  assert(stats.external_bytes == 0);
  index = heap_index();
  assert(!allocated(&index, payload_address) &&
         !allocated(&index, reply_address));
  free(index.pages);
  puts("queued async generator requests retain and charge their payloads");
}

int main(void) {
  static const uint8_t edges[] = {TSLLVM_EDGE_BOXED, TSLLVM_EDGE_RAW,
                                  TSLLVM_EDGE_NONE, TSLLVM_FRAME_EDGE_END};
  tsv closure = tsllvm_rt_closure(NULL, TSV_UNDEFINED, TSV_UNDEFINED, 0, 0, 0);
  tsv owner = tsllvm_rt_frame_create(closure, NULL, 3, edges);
  tsresume_frame *frame = tsllvm_rt_frame_ref(owner);
  tsstr *label = ascii("box");
  tscell *cell = tsllvm_rt_cell(from_str(ascii("cell")));
  uintptr_t scalar = (uintptr_t)ascii("scalar");
  tsllvm_rt_frame_store(frame, 0, from_str(label));
  tsllvm_rt_frame_store(frame, 1, (uintptr_t)cell);
  tsllvm_rt_frame_store(frame, 2, scalar);
  uintptr_t boxed = (uintptr_t)label, raw = (uintptr_t)cell;

  tsheap_roots root;
  tsllvm_rt_heap_push_roots(&root, &owner, 1, HEAP_ROOT_BOXED);
  assert(tsllvm_rt_heap_collect_explicit());
  tsheap_index index = heap_index();
  assert(allocated(&index, boxed) && allocated(&index, raw));
  assert(!allocated(&index, scalar));
  free(index.pages);
  puts("suspended spills trace boxed values and aliases only");

  frame->state = FRAME_COMPLETED;
  assert(tsllvm_rt_heap_collect_explicit());
  index = heap_index();
  assert(!allocated(&index, boxed) && !allocated(&index, raw));
  free(index.pages);
  tsllvm_rt_heap_pop_roots(&root);
  puts("completed frames release their spills");
  check_disposal_roots();
  check_async_generator_requests();
}
