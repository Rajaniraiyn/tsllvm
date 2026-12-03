#ifndef TSLLVM_HEAP_ROOTS_H
#define TSLLVM_HEAP_ROOTS_H

#include "../core/tsllvm_cold_path.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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

// Generated frames own two ranges and store boxed words before raw addresses.
typedef struct {
  tsheap_roots boxed;
  tsheap_roots raw;
} tsheap_frame_roots;

void tsllvm_rt_heap_push_frame(tsheap_frame_roots *frame, const uint64_t *slots,
                               uint64_t boxed, uint64_t raw);
void tsllvm_rt_heap_pop_frame(tsheap_frame_roots *frame);

struct tsresume_frame;
int32_t tsllvm_rt_heap_poll_due(void);
int32_t tsllvm_rt_heap_resume_poll_due(const struct tsresume_frame *frame);

typedef void (*tsheap_root_visitor)(void *owner, void *context);

// The callback receives allocation bases. It may visit the same owner more
// than once, and must leave the JS heap intact. Reclamation requires success.
bool tsllvm_rt_visit_heap_roots(tsheap_root_visitor visit, void *context);

typedef struct tsheap_index tsheap_index;

#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
#define TSLLVM_NATIVE_STACK_ROOTS 1

__attribute__((visibility("hidden"))) void
heap_visit_native_word(const tsheap_index *index, uint64_t word,
                       tsheap_root_visitor visit, void *context);

__attribute__((visibility("hidden"))) RT_COLD bool
heap_visit_native_roots(const tsheap_index *index, tsheap_root_visitor visit,
                        void *context);
#endif

#endif
