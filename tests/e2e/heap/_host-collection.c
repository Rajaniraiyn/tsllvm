#include "_runtime-probe.h"

void tsjs_main(void) {}

const uint64_t *const *tsjs_heap_roots(uint64_t *boxed, uint64_t *count) {
  *boxed = *count = 0;
  return NULL;
}

int main(void) {
#ifdef __APPLE__
  tsllvm_rt_program_heap_roots = tsjs_heap_roots;
#endif
  setenv("TSLLVM_GC_STRESS", "1", 1);
  heap_begin_host_collection();
  tsv target = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsv weak = collection_constructor(COLLECTION_WEAK_REF, TSV_NULL, &target, 1,
                                    TSV_NULL);
  tsheap_roots range;
  tsllvm_rt_heap_push_roots(&range, &weak, 1, HEAP_ROOT_BOXED);
  heap_collect_at_host_boundary();
  assert(weak_ref_deref(TSV_UNDEFINED, weak, NULL, 0, TSV_UNDEFINED) == target);
  checkpoint(false);
  heap_collect_at_host_boundary();
  assert(weak_ref_deref(TSV_UNDEFINED, weak, NULL, 0, TSV_UNDEFINED) ==
         TSV_UNDEFINED);
  puts("a held target clears after the host checkpoint");

  tsllvm_rt_heap_pop_roots(&range);
  for (unsigned i = 0; i < 64; ++i) {
    binary_new_buffer(TSV_NULL, 512 * 1024, 512 * 1024, false, false);
    heap_collect_at_host_boundary();
  }
  assert(heap_collections == 66 && heap_span_bytes == 0);
  puts("stress collection reclaims backing buffers between host turns");

  tscell *cell = tsllvm_rt_cell(from_str(ascii("cell")));
  uint64_t slots[] = {from_str(ascii("value")), (uintptr_t)cell};
  assert(tsllvm_rt_heap_poll_due());
  tsllvm_rt_heap_poll(slots, 1, 1);
  assert(str_eq(as_str(slots[0]), ascii("value")));
  assert(str_eq(as_str(*cell), ascii("cell")));
  puts("entry polls preserve published boxed values and raw aliases");
}
