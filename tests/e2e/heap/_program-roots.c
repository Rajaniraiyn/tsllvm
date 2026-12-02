#include "_runtime-probe.h"

static uint64_t module_slot, literal_cache;

const uint64_t *const *tsjs_heap_roots(uint64_t *boxed, uint64_t *count) {
  static const uint64_t *const slots[] = {&module_slot, &literal_cache};
  *boxed = 1;
  *count = sizeof slots / sizeof *slots;
  return slots;
}

void tsjs_main(void) {}

int main(void) {
#ifdef __APPLE__
  tsllvm_rt_program_heap_roots = tsjs_heap_roots;
#endif
  module_slot = from_str(ascii("module binding"));
  tsstr *literal = tsllvm_rt_string_ref_lit(&literal_cache, "cached", 6);
  uintptr_t first = (uintptr_t)as_str(module_slot);
  uintptr_t second = (uintptr_t)literal;
  assert(tsllvm_rt_heap_collect_explicit());
  assert(str_eq(as_str(module_slot), ascii("module binding")));
  assert(tsllvm_rt_string_ref_lit(&literal_cache, "cached", 6) == literal);
  tsheap_index index = heap_index();
  assert(heap_lookup(&index, first).page && heap_lookup(&index, second).page);
  free(index.pages);
  puts("module bindings and raw literal caches survive collection");

  module_slot = TSV_UNDEFINED;
  literal_cache = 0;
  assert(tsllvm_rt_heap_collect_explicit());
  assert(!heap_pages);
  puts("cleared program roots release their objects");
}
