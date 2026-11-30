#ifndef TSLLVM_HEAP_ROOTS_H
#define TSLLVM_HEAP_ROOTS_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
  HEAP_ROOT_BOXED,
  HEAP_ROOT_RAW,
} tsheap_root_rep;

typedef struct tsheap_roots {
  struct tsheap_roots *previous;
  const void *slots;
  size_t count;
  tsheap_root_rep representation;
} tsheap_roots;

// The caller owns the range record and its slots until it pops the record.
void tsllvm_rt_heap_push_roots(tsheap_roots *range, const void *slots,
                               size_t count, tsheap_root_rep representation);
void tsllvm_rt_heap_pop_roots(tsheap_roots *range);

typedef void (*tsheap_root_visitor)(void *owner, void *context);

// The callback receives allocation bases. It may visit the same owner more
// than once, and must leave the JS heap intact. Reclamation requires success.
bool tsllvm_rt_visit_heap_roots(tsheap_root_visitor visit, void *context);

#endif
