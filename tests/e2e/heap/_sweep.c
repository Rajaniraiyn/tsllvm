#define TSLLVM_HEAP_EXPLICIT_STRESS
#include "_runtime-probe.h"

void tsjs_main(void) {}

static size_t reserved_payload_bytes(void) {
  size_t bytes = 0;
  for (const tsheap_page *page = heap_pages; page; page = page->next)
    bytes += page->stride * page->capacity;
  return bytes;
}

int main(int argc, char **argv) {
  bool stress = argc == 2 && strcmp(argv[1], "--stress") == 0;
  tsstr *live = ascii("survives");
  tsv root = from_str(live);
  tsheap_roots range;
  tsllvm_rt_heap_push_roots(&range, &root, 1, HEAP_ROOT_BOXED);

  tsstr *dead = str_alloc(live->len);
  uintptr_t dead_address = (uintptr_t)dead;
  uintptr_t large_address = (uintptr_t)str_alloc(4096);
  assert(tsllvm_rt_heap_collect_explicit());
  tsheap_index index = heap_index();
  assert(!heap_lookup(&index, dead_address).page);
  assert(!heap_lookup(&index, large_address).page);
  free(index.pages);
  assert((uintptr_t)str_alloc(live->len) == dead_address);
  puts("free slot reused; large span released");

  enum { MIN_SCRATCH_LENGTH = 16, SCRATCH_LENGTHS = 64 };
  const size_t min_size = sizeof(tsstr) + MIN_SCRATCH_LENGTH * sizeof(uint16_t);
  const size_t max_size = min_size + (SCRATCH_LENGTHS - 1) * sizeof(uint16_t);
  const size_t first_class = (min_size - 1) / HEAP_QUANTUM;
  const size_t last_class = (max_size - 1) / HEAP_QUANTUM;
  // Between collections this loop needs one page per scratch size class
  // and one page for the live string.
  const size_t payload_limit = (last_class - first_class + 2) * HEAP_PAGE_BYTES;
  size_t limit = stress ? 2048 : 60000;
  heap_stress_allocation = stress;
  for (size_t i = 0; i < limit; ++i) {
    if (!stress && i % 128 == 0)
      assert(tsllvm_rt_heap_collect_explicit());
    tsstr *scratch = str_alloc(MIN_SCRATCH_LENGTH + i % SCRATCH_LENGTHS);
    scratch->units[0] = (uint16_t)i;
    assert(reserved_payload_bytes() < payload_limit);
  }
  heap_stress_allocation = false;
  assert(str_eq(live, ascii("survives")));
  size_t used = reserved_payload_bytes();
  tsllvm_rt_heap_pop_roots(&range);
  assert(tsllvm_rt_heap_collect_explicit());
  assert(used > 0 && reserved_payload_bytes() == 0);
  puts("allocation loop stays bounded");

  heap_alloc_layout(32, HEAP_OPAQUE);
  assert(!tsllvm_rt_heap_collect_explicit());
  assert(reserved_payload_bytes() > 0);
  puts("opaque allocations prevent sweep");
}
