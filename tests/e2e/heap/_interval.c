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
  const size_t mib = 1024 * 1024;
  unsetenv("TSLLVM_DISABLE_GC");
  unsetenv("TSLLVM_GC_STRESS");

  tsv live = binary_new_buffer(TSV_NULL, 5 * mib, 5 * mib, false, false);
  tsheap_roots range;
  tsllvm_rt_heap_push_roots(&range, &live, 1, HEAP_ROOT_BOXED);
  assert(heap_allocation_debt < 8 * mib);
  heap_charge_allocation(8 * mib - heap_allocation_debt - 1);
  assert(!tsllvm_rt_heap_poll_due());
  heap_charge_allocation(1);
  assert(tsllvm_rt_heap_poll_due());
  heap_collect_at_host_boundary();
  assert(heap_collections == 1);
  assert(heap_last_live_bytes >= 5 * mib);
  assert(heap_collection_interval == 2 * heap_last_live_bytes);

  tsllvm_rt_heap_pop_roots(&range);
  heap_charge_allocation(heap_collection_interval - 1);
  assert(!tsllvm_rt_heap_poll_due());
  heap_charge_allocation(1);
  assert(tsllvm_rt_heap_poll_due());
  heap_collect_at_host_boundary();
  assert(heap_collections == 2 && heap_last_live_bytes == 0);
  assert(heap_collection_interval == 8 * mib);

  puts("collection grows with live heap and resets to the 8 MiB floor");
}
