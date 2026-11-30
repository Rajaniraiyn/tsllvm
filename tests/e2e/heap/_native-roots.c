#define _GNU_SOURCE

#include "../../../runtime/tsllvm_rt.h"

#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#define RT_COLD __attribute__((cold, noinline))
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

#include "../../../runtime/tsllvm_heap.c"
#include "../../../runtime/tsllvm_heap_roots.c"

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
} root_probe;

static void note_owner(void *owner, void *context) {
  root_probe *probe = context;
  for (size_t i = 0; i < 2; i++)
    if (~(uintptr_t)owner == probe->encoded_owners[i])
      probe->found[i] = true;
}

int main(void) {
  void *small = heap_alloc(32);
  void *large = heap_alloc(2048);
  tsheap_index index = heap_index();
  assert(heap_owner(&index, box_root(small)) == small);
  assert(heap_owner(&index, (uintptr_t)large + 2047) == large);
  assert(!heap_owner(&index, (uintptr_t)large + 2048));
  assert(!heap_owner(&index, (uintptr_t)small + 32));
  assert(!heap_owner(&index, TSV_UNDEFINED));
#if !TSV_USE_JSC
  assert(!heap_owner(&index, (uintptr_t)small | TSV_NANBOX_SMALL_BIGINT));
#endif
  free(index.pages);
  puts("span membership");

  root_probe probe = {.encoded_owners = {~(uintptr_t)small, ~(uintptr_t)large}};
#if defined(__x86_64__)
  register uint64_t boxed __asm__("r12") = box_root(small);
#else
  register uint64_t boxed __asm__("x19") = box_root(small);
#endif
  volatile uintptr_t interior = (uintptr_t)large + 1024;
  __asm__ volatile("" : "+r"(boxed) : "m"(interior) : "memory");
  assert(tsllvm_rt_visit_native_roots(note_owner, &probe));
  __asm__ volatile("" : "+r"(boxed) : "m"(interior) : "memory");
  assert(probe.found[0] && probe.found[1]);
  puts("stack and saved register roots");
}
