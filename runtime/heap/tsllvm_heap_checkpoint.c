// The compiler drains the host only on an entry's terminal edge. At these
// boundaries no JS activation is running and the dispatcher owns its queue.
#ifdef TSLLVM_PUBLISHED_HEAP_ROOTS
#include <sys/resource.h>

enum { HEAP_MIN_COLLECTION_INTERVAL = 8 * 1024 * 1024 };

static size_t heap_collection_interval = HEAP_MIN_COLLECTION_INTERVAL;
static size_t heap_collections, heap_last_live_bytes;
// Diagnostic counters for TSLLVM_GC_STATS. Both are off the allocation path.
static size_t heap_due_polls, heap_boundary_checks;
static uint64_t heap_pause_ns;
static bool heap_collection_started, heap_collection_enabled;
static bool heap_collection_stress, heap_report_stats;

static uint64_t heap_now_ns(void) {
  struct timespec time;
  clock_gettime(CLOCK_MONOTONIC, &time);
  return (uint64_t)time.tv_sec * 1000000000 + time.tv_nsec;
}
#endif

static void heap_begin_host_collection(void) {
#ifdef TSLLVM_PUBLISHED_HEAP_ROOTS
  if (heap_collection_started)
    return;
  heap_collection_started = true;
  // A program root table, even an empty one, certifies the generated ABI.
  heap_collection_enabled =
      heap_program_roots() && !getenv("TSLLVM_DISABLE_GC");
  heap_report_stats = getenv("TSLLVM_GC_STATS") != NULL;
  if (heap_collection_enabled)
    heap_collection_stress = getenv("TSLLVM_GC_STRESS") != NULL;
#endif
}

int32_t tsllvm_rt_heap_poll_due(void) {
#ifdef TSLLVM_PUBLISHED_HEAP_ROOTS
  if (!heap_collection_started)
    heap_begin_host_collection();
  return heap_collection_enabled && heap_pages &&
         (heap_collection_stress ||
          heap_allocation_debt >= heap_collection_interval);
#else
  return 0;
#endif
}

static void heap_collect_at_host_boundary(void) {
#ifdef TSLLVM_PUBLISHED_HEAP_ROOTS
  ++heap_boundary_checks;
  if (!tsllvm_rt_heap_poll_due())
    return;

  uint64_t before = heap_report_stats ? heap_now_ns() : 0;
  tsheap_trace_stats stats;
  size_t debt = heap_allocation_debt;
  heap_allocation_debt = 0;
  if (!heap_collect_published(&stats)) {
    // An uncovered allocation can carry edges outside the known layouts.
    heap_allocation_debt = debt;
    heap_collection_enabled = false;
    return;
  }
  if (heap_report_stats)
    heap_pause_ns += heap_now_ns() - before;
  ++heap_collections;
  heap_last_live_bytes = stats.external_bytes > SIZE_MAX - stats.live_bytes
                             ? SIZE_MAX
                             : stats.live_bytes + stats.external_bytes;
  size_t next_interval =
      heap_last_live_bytes > SIZE_MAX / 2 ? SIZE_MAX : 2 * heap_last_live_bytes;
  heap_collection_interval = next_interval > HEAP_MIN_COLLECTION_INTERVAL
                                 ? next_interval
                                 : HEAP_MIN_COLLECTION_INTERVAL;
#endif
}

RT_COLD_PATH void tsllvm_rt_heap_poll(const uint64_t *slots, uint64_t boxed,
                                      uint64_t raw) {
  tsheap_frame_roots roots;
#ifdef TSLLVM_PUBLISHED_HEAP_ROOTS
  ++heap_due_polls;
#endif
  tsllvm_rt_heap_push_frame(&roots, slots, boxed, raw);
  heap_collect_at_host_boundary();
  tsllvm_rt_heap_pop_frame(&roots);
}

#ifndef TSLLVM_PUBLISHED_HEAP_ROOTS
static void heap_report_occupancy(void) {}
#else
enum { HEAP_LAYOUT_LIMIT = HEAP_STACK_SNAPSHOT + 1 };

static void heap_report_layouts(const char *label, const size_t *bytes) {
  fprintf(stderr, "tsllvm gc %s", label);
  for (unsigned layout = 0; layout < HEAP_LAYOUT_LIMIT; ++layout)
    if (bytes[layout])
      fprintf(stderr, " %u=%zu", layout, bytes[layout]);
  fputc('\n', stderr);
}

// Slot bytes by layout id (the tsheap_layout order): every occupied slot,
// then the slots reachable from the published roots at exit. Occupied bytes
// far above reachable bytes mean collection did not run; close values mean
// something still references the garbage.
static void heap_report_occupancy(void) {
  size_t occupied[HEAP_LAYOUT_LIMIT] = {0}, reachable[HEAP_LAYOUT_LIMIT] = {0};
  size_t pages = 0;
  for (tsheap_page *page = heap_pages; page; page = page->next, ++pages)
    for (size_t slot = 0; slot < page->used; ++slot) {
      unsigned layout = page->layouts[slot] & ~HEAP_MARKED;
      if (layout != HEAP_FREE && layout < HEAP_LAYOUT_LIMIT)
        occupied[layout] += page->stride;
    }
  tsheap_marker marker = {.index = heap_index()};
  heap_mark_roots(&marker);
  heap_mark_closure(&marker);
  for (size_t i = 0; i < marker.count; ++i) {
    unsigned layout = *heap_slot_layout(marker.work[i]) & ~HEAP_MARKED;
    if (layout < HEAP_LAYOUT_LIMIT)
      reachable[layout] += marker.work[i].page->stride;
  }
  heap_mark_dispose(&marker, true);
  fprintf(stderr,
          "tsllvm gc detail enabled=%d root_table=%d opaque=%d pages=%zu "
          "arena_bytes=%zu due_polls=%zu boundary_checks=%zu debt=%zu\n",
          heap_collection_enabled, heap_program_roots() != NULL,
          heap_has_opaque_allocations, pages, heap_span_bytes, heap_due_polls,
          heap_boundary_checks, heap_allocation_debt);
  heap_report_layouts("occupied", occupied);
  heap_report_layouts("reachable", reachable);
}
#endif

static void heap_report_host_collection(void) {
#ifdef TSLLVM_PUBLISHED_HEAP_ROOTS
  if (!heap_collection_started)
    heap_begin_host_collection();
  if (!heap_report_stats)
    return;
  heap_report_stats = false;
  struct rusage usage = {0};
  getrusage(RUSAGE_SELF, &usage);
  long peak_rss_kib = usage.ru_maxrss;
#if defined(__APPLE__)
  // Darwin reports ru_maxrss in bytes.
  peak_rss_kib /= 1024;
#endif
  fprintf(stderr,
          "tsllvm gc collections=%zu live_bytes=%zu peak_arena_bytes=%zu "
          "pause_ns=%llu maxrss_kib=%ld\n",
          heap_collections, heap_last_live_bytes, heap_peak_span_bytes,
          (unsigned long long)heap_pause_ns, peak_rss_kib);
  if (heap_occupancy_report)
    heap_occupancy_report();
#endif
}
