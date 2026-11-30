#ifndef TSLLVM_HEAP_TRACE_H
#define TSLLVM_HEAP_TRACE_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
  size_t live_bytes;
  size_t external_bytes;
  size_t opaque_allocations;
  bool native_roots_complete;
} tsheap_trace_stats;

// Observes the graph and reports coverage. This entry point leaves the marks
// and allocation state as they were on entry.
tsheap_trace_stats tsllvm_rt_heap_trace(void);

// The caller must publish every live edge into the arena as an explicit root
// before calling this safepoint. Returns false if a layout is still opaque.
bool tsllvm_rt_heap_collect_explicit(void);

#endif
