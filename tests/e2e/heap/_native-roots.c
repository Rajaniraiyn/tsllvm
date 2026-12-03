#define _GNU_SOURCE

#include "../../../runtime/core/tsllvm_cold_path.h"
#include "../../../runtime/core/tsllvm_rt.h"

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RT_INLINE static inline __attribute__((always_inline))

static _Noreturn void fatal(const char *message) {
  fputs(message, stderr);
  abort();
}

static void *xrealloc(void *pointer, size_t size) {
  void *result = realloc(pointer, size);
  if (!result)
    fatal("out of memory");
  return result;
}

static _Thread_local tsv pending_exception = TSV_HOLE;

#include "../../../runtime/heap/tsllvm_heap.c"
#include "../../../runtime/heap/tsllvm_heap_roots.c"

static uint64_t box_root(void *pointer) {
  uint64_t bits = (uintptr_t)pointer;
#if !TSV_USE_JSC
  bits |= TSV_NANBOX_STRING;
#endif
  return bits;
}

typedef struct {
  uintptr_t encoded_owners[2];
  bool found[2];
  size_t explicit_count;
  uintptr_t explicit_owners[3];
} root_probe;

static void note_owner(void *owner, void *context) {
  root_probe *probe = context;
  if (probe->explicit_count < 3)
    assert((uintptr_t)owner == probe->explicit_owners[probe->explicit_count++]);
  for (size_t i = 0; i < 2; i++)
    if (~(uintptr_t)owner == probe->encoded_owners[i])
      probe->found[i] = true;
}

int main(void) {
  void *small = heap_alloc_layout(32, HEAP_LEAF);
  void *large = heap_alloc_layout(2048, HEAP_LEAF);
  tsheap_index index = heap_index();
  assert(heap_slot_base(
             heap_lookup(&index, heap_unbox_root(box_root(small)))) == small);
  assert(heap_slot_base(heap_lookup(&index, (uintptr_t)large + 2047)) == large);
  assert(!heap_lookup(&index, (uintptr_t)large + 2048).page);
  assert(!heap_lookup(&index, (uintptr_t)small + 32).page);
  assert(!heap_unbox_root(TSV_UNDEFINED));
#if !TSV_USE_JSC
  assert(!heap_unbox_root((uintptr_t)small | TSV_NANBOX_SMALL_BIGINT));
#endif
  free(index.pages);
  puts("span membership");

  void *exception = heap_alloc_layout(32, HEAP_LEAF);
  void *raw_owner = heap_alloc_layout(32, HEAP_LEAF);
  void *boxed_owner = heap_alloc_layout(32, HEAP_LEAF);
  root_probe probe = {.encoded_owners = {~(uintptr_t)small, ~(uintptr_t)large},
                      .explicit_owners = {(uintptr_t)exception,
                                          (uintptr_t)raw_owner,
                                          (uintptr_t)boxed_owner}};
  uint64_t *exact = xrealloc(NULL, 3 * sizeof *exact);
  exact[0] = TSV_UNDEFINED;
  exact[1] = box_root(boxed_owner);
  exact[2] = (uintptr_t)raw_owner + 3;
  tsheap_roots boxed_range, raw_range;
  pending_exception = box_root(exception);
  tsllvm_rt_heap_push_roots(&boxed_range, exact, 2, HEAP_ROOT_BOXED);
  tsllvm_rt_heap_push_roots(&raw_range, exact + 2, 1, HEAP_ROOT_RAW);
#if defined(__x86_64__)
  register uint64_t boxed __asm__("r12") = box_root(small);
#else
  register uint64_t boxed __asm__("x19") = box_root(small);
#endif
  volatile uintptr_t interior = (uintptr_t)large + 1024;
  __asm__ volatile("" : "+r"(boxed) : "m"(interior) : "memory");
  assert(tsllvm_rt_visit_heap_roots(note_owner, &probe));
  __asm__ volatile("" : "+r"(boxed) : "m"(interior) : "memory");
  tsllvm_rt_heap_pop_roots(&raw_range);
  tsllvm_rt_heap_pop_roots(&boxed_range);
  free(exact);
  assert(probe.explicit_count == 3);
  assert(probe.found[0] && probe.found[1]);
  puts("explicit boxed, raw, and exception roots");
  puts("stack and saved register roots");
}
