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
  unsetenv("TSLLVM_DISABLE_GC");
  unsetenv("TSLLVM_GC_STRESS");
  tsv map = collection_new(COLLECTION_MAP, TSV_NULL);
  tsordered_table *table = &as_collection(map)->data.table;
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, &map, 1, HEAP_ROOT_BOXED);
  assert(!tsllvm_rt_heap_poll_due());

  for (size_t i = 0; i < 150000; ++i)
    collection_put(table, from_d(i), from_d(i + 1));
  assert(tsllvm_rt_heap_poll_due());
  size_t retained = table->capacity * sizeof *table->buckets +
                    table->count * sizeof(tscollection_entry);
  size_t debt = heap_allocation_debt;
  collection_put(table, from_d(0), from_d(7));
  assert(heap_allocation_debt == debt);
  heap_collect_at_host_boundary();
  assert(heap_last_live_bytes >= retained);
  assert(heap_collection_interval == 2 * heap_last_live_bytes);
  assert(collection_find(table, from_d(0))->value == from_d(7));
  puts("table allocations trigger collection and live storage sets its budget");

  tsllvm_rt_heap_pop_roots(&roots);
  assert(tsllvm_rt_heap_collect_explicit());
  assert(heap_span_bytes == 0);
  puts("unreachable tables release their arena slots");
}
