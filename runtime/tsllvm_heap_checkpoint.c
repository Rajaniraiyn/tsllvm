// The compiler drains the host only on an entry's terminal edge. At these
// boundaries no JS activation is running and the dispatcher owns its queue.
#ifdef TSLLVM_NATIVE_STACK_ROOTS
#include <sys/resource.h>

enum { HEAP_MIN_COLLECTION_INTERVAL = 2 * 1024 * 1024 };

static size_t heap_collection_interval = HEAP_MIN_COLLECTION_INTERVAL;
static size_t heap_collections, heap_last_live_bytes;
static uint64_t heap_pause_ns;
static bool heap_collection_enabled, heap_collection_stress, heap_report_stats;

static uint64_t heap_now_ns(void) {
  struct timespec time;
  clock_gettime(CLOCK_MONOTONIC, &time);
  return (uint64_t)time.tv_sec * 1000000000 + time.tv_nsec;
}
#endif

static void heap_begin_host_collection(void) {
#ifdef TSLLVM_NATIVE_STACK_ROOTS
  // A program root table, even an empty one, certifies the generated ABI.
  heap_collection_enabled = tsjs_heap_roots && !getenv("TSLLVM_DISABLE_GC");
  if (heap_collection_enabled) {
    heap_collection_stress = getenv("TSLLVM_GC_STRESS") != NULL;
    heap_report_stats = getenv("TSLLVM_GC_STATS") != NULL;
  }
#endif
}

static void heap_collect_at_host_boundary(void) {
#ifdef TSLLVM_NATIVE_STACK_ROOTS
  if (!heap_collection_enabled || !heap_pages ||
      (!heap_collection_stress &&
       heap_allocation_debt < heap_collection_interval))
    return;

  uint64_t before = heap_report_stats ? heap_now_ns() : 0;
  tsheap_trace_stats stats;
  if (!heap_collect_published(&stats)) {
    // An uncovered allocation can carry edges outside the known layouts.
    heap_collection_enabled = false;
    return;
  }
  if (heap_report_stats)
    heap_pause_ns += heap_now_ns() - before;
  ++heap_collections;
  heap_allocation_debt = 0;
  heap_last_live_bytes = stats.external_bytes > SIZE_MAX - stats.live_bytes
                             ? SIZE_MAX
                             : stats.live_bytes + stats.external_bytes;
  heap_collection_interval = heap_last_live_bytes > HEAP_MIN_COLLECTION_INTERVAL
                                 ? heap_last_live_bytes
                                 : HEAP_MIN_COLLECTION_INTERVAL;
#endif
}

static void heap_report_host_collection(void) {
#ifdef TSLLVM_NATIVE_STACK_ROOTS
  if (!heap_report_stats)
    return;
  struct rusage usage = {0};
  getrusage(RUSAGE_SELF, &usage);
  fprintf(stderr,
          "tsllvm gc collections=%zu live_bytes=%zu peak_arena_bytes=%zu "
          "pause_ns=%llu maxrss_kib=%ld\n",
          heap_collections, heap_last_live_bytes, heap_peak_span_bytes,
          (unsigned long long)heap_pause_ns, usage.ru_maxrss);
#endif
}
