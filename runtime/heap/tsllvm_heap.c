// Included by tsllvm_rt.c for executable builds. Allocations retain their
// addresses for the lifetime of a page.
#ifdef __clang__
#define TSLLVM_HEAP_ASAN __has_feature(address_sanitizer)
#else
#define TSLLVM_HEAP_ASAN 0
#endif

enum {
  HEAP_PAGE_BYTES = 16 * 1024,
  HEAP_QUANTUM = _Alignof(max_align_t),
  HEAP_SMALL_LIMIT = 256,
  HEAP_SIZE_CLASSES = HEAP_SMALL_LIMIT / HEAP_QUANTUM,
};

_Static_assert(HEAP_SMALL_LIMIT % HEAP_QUANTUM == 0,
               "heap size classes must preserve payload alignment");

typedef enum {
  HEAP_FREE,
  HEAP_OPAQUE,
  HEAP_LEAF,
  HEAP_CELL,
  HEAP_STRING,
  HEAP_OBJECT,
  HEAP_ARRAY,
  HEAP_FUNCTION,
  HEAP_ACCESSOR,
  HEAP_WATCH_LINK,
  HEAP_PRIVATE_ELEMENT,
  HEAP_CLASS,
  HEAP_SHAPE,
  HEAP_COLLECTION,
  HEAP_COLLECTION_ITERATOR,
  HEAP_BUFFER,
  HEAP_VIEW,
  HEAP_FOR_IN,
  HEAP_NATIVE_ITERATOR,
  HEAP_INTL_SEGMENT_ITERATOR,
  HEAP_ITERATOR_RECORD,
  HEAP_WRAPPED_ITERATOR,
  HEAP_ITERATOR_HELPER,
  HEAP_ASYNC_ITERATOR,
  HEAP_ARRAY_FROM_ASYNC,
  HEAP_REGEXP,
  HEAP_REGEXP_ITERATOR,
  HEAP_PROXY,
  HEAP_SYMBOL_REGISTRY,
  HEAP_GENERATOR,
  HEAP_ASYNC_GENERATOR,
  HEAP_TIMER,
  HEAP_PROMISE,
  HEAP_RESOLVING,
  HEAP_CAPABILITY,
  HEAP_FINALLY,
  HEAP_FINALLY_VALUE,
  HEAP_COMBINE,
  HEAP_COMBINE_ELEMENT,
  HEAP_DISPOSABLE_STACK,
  HEAP_DISPOSAL_SCOPE,
  HEAP_DISPOSABLE_RESOURCE,
  HEAP_ASYNC_DISPOSAL,
  HEAP_URL_PARAMS,
  HEAP_URL_PARAMS_ITERATOR,
  HEAP_FFI_LIBRARY,
  HEAP_STACK_SNAPSHOT,
} tsheap_layout;

#ifdef TSLLVM_HEAP_CENSUS
#include "tsllvm_heap_census.c"
#endif

typedef struct tsheap_page {
  struct tsheap_page *next;
  struct tsheap_page *reusable_next;
  size_t stride;
  size_t used;
  size_t capacity;
  size_t first_free;
  unsigned char *layouts;
#ifdef TSLLVM_HEAP_CENSUS
  tsheap_census_slot *census_slots;
#endif
#if TSLLVM_HEAP_ASAN
  unsigned char *bytes;
#else
  _Alignas(max_align_t) unsigned char bytes[];
#endif
} tsheap_page;

// Each executable has one mutator. Keep its allocator state thread-local so
// the allocation hot path needs no synchronization.
static _Thread_local tsheap_page *heap_pages;
#if !TSLLVM_HEAP_ASAN
static _Thread_local tsheap_page *heap_current[HEAP_SIZE_CLASSES];
static _Thread_local tsheap_page *heap_reusable[HEAP_SIZE_CLASSES];
#endif
static _Thread_local size_t heap_allocation_debt;
static _Thread_local size_t heap_span_bytes;
static _Thread_local size_t heap_peak_span_bytes;
static _Thread_local bool heap_has_opaque_allocations;

static void heap_charge_debt(size_t bytes) {
  heap_allocation_debt = bytes > SIZE_MAX - heap_allocation_debt
                             ? SIZE_MAX
                             : heap_allocation_debt + bytes;
}

static void heap_charge_allocation(size_t bytes) {
  heap_charge_debt(bytes);
#ifdef TSLLVM_HEAP_CENSUS
  census_native_bytes += bytes;
#endif
}

// Native storage retired by its owner, with live bytes counted by the marker.
static __attribute__((alloc_size(1))) void *heap_alloc_external(size_t bytes) {
  void *allocation = xrealloc(NULL, bytes);
  heap_charge_allocation(bytes);
  return allocation;
}

static void heap_begin_host_collection(void);
// TSLLVM_GC_STATS detail. Set by the first page so an executable that never
// allocates does not link the marker for it.
static void heap_report_occupancy(void);
static void (*heap_occupancy_report)(void);
static void heap_collect_at_host_boundary(void);
static void heap_report_host_collection(void);

#ifdef TSLLVM_HEAP_EXPLICIT_STRESS
bool tsllvm_rt_heap_collect_explicit(void);
static bool heap_stress_allocation;
#endif

static RT_COLD tsheap_page *heap_new_page(size_t stride, size_t capacity) {
  if (stride > (SIZE_MAX - sizeof(tsheap_page) - capacity) / capacity)
    fatal("out of memory");
  size_t bytes = capacity * stride;
  size_t reserved = sizeof(tsheap_page) + bytes + capacity;
#if TSLLVM_HEAP_ASAN
  // Use a separate payload block so ASan checks both object boundaries.
  tsheap_page *page = xrealloc(NULL, sizeof *page + capacity);
  unsigned char *payload = xrealloc(NULL, bytes);
#else
  tsheap_page *page = malloc(reserved);
  if (!page)
    fatal("out of memory");
  unsigned char *payload = page->bytes;
#endif
  uintptr_t start = (uintptr_t)payload;
  if (start > TSV_POINTER_MASK || bytes - 1 > TSV_POINTER_MASK - start)
    fatal("heap pointer outside the 48-bit value payload");
#if TSV_USE_JSC
  if (start < TSV_JSC_HEAP_START)
    fatal("heap pointer in the immediate value range");
#endif
  *page = (tsheap_page){.next = heap_pages,
                        .stride = stride,
                        .capacity = capacity,
#if TSLLVM_HEAP_ASAN
                        .layouts = (unsigned char *)(page + 1),
                        .bytes = payload};
#else
                        .layouts = payload + bytes};
#endif
  heap_pages = page;
  heap_occupancy_report = heap_report_occupancy;
#ifdef TSLLVM_HEAP_CENSUS
  page->census_slots = xcalloc(capacity, sizeof *page->census_slots);
#endif
  heap_charge_debt(reserved);
  heap_span_bytes += reserved;
  if (heap_span_bytes > heap_peak_span_bytes)
    heap_peak_span_bytes = heap_span_bytes;
  return page;
}

#ifdef TSLLVM_HEAP_CENSUS
static _Thread_local const char *census_native_site;
static _Thread_local size_t census_requested;
static _Thread_local void *census_last_address;
static _Thread_local tsheap_census_slot *census_last_slot;
static _Thread_local size_t census_previous_peak;

static void census_account(tsheap_census_slot *slot, size_t id, size_t bytes) {
  tsheap_census_site *site = &census_sites[id - 1];
  *slot = (tsheap_census_slot){.site = id, .bytes = bytes, .turn = census_turn};
  census_previous_peak = site->peak;
  ++site->allocated;
  ++site->pending;
  if (site->pending > site->peak)
    site->peak = site->pending;
  site->allocated_bytes += bytes;
  site->live_bytes += bytes;
}
#endif

RT_INLINE void heap_record_layout(tsheap_page *page, size_t slot,
                                  tsheap_layout layout) {
  page->layouts[slot] = (unsigned char)layout;
#ifdef TSLLVM_HEAP_CENSUS
  const char *name = census_native_site;
  // String headers can only retain their immutable leaf backing.
  unsigned placement = layout == HEAP_STRING ? 6 : 7;
  size_t id = census_find_site(name, layout, placement);
  census_last_address = page->bytes + slot * page->stride;
  census_last_slot = &page->census_slots[slot];
  census_account(census_last_slot, id, census_requested);
#endif
}

#if !TSLLVM_HEAP_ASAN
static RT_COLD tsheap_page *heap_grow(size_t index, size_t stride) {
  size_t slots = (HEAP_PAGE_BYTES - sizeof(tsheap_page)) / (stride + 1);
  tsheap_page *page = heap_new_page(stride, slots);
  heap_current[index] = page;
  return page;
}

RT_INLINE void *heap_bump(tsheap_page *page, size_t stride,
                          tsheap_layout layout) {
  void *result = page->bytes + page->used * stride;
  heap_record_layout(page, page->used++, layout);
  return result;
}

static RT_COLD_PATH void *heap_alloc_slow(size_t index, size_t stride,
                                          tsheap_layout layout) {
  tsheap_page *page = heap_reusable[index];
  if (!page)
    return heap_bump(heap_grow(index, stride), stride, layout);
  if (page->first_free) {
    size_t slot = page->first_free - 1;
    void *result = page->bytes + slot * stride;
    memcpy(&page->first_free, result, sizeof page->first_free);
    heap_record_layout(page, slot, layout);
    if (!page->first_free && page->used == page->capacity)
      heap_reusable[index] = page->reusable_next;
    return result;
  }
  // This partially used page can supply fresh slots through the usual path.
  heap_reusable[index] = page->reusable_next;
  heap_current[index] = page;
  return heap_bump(page, stride, layout);
}
#endif

RT_INLINE __attribute__((returns_nonnull, assume_aligned(HEAP_QUANTUM))) void *
heap_alloc_layout(size_t size, tsheap_layout layout) {
#ifdef TSLLVM_HEAP_EXPLICIT_STRESS
  if (heap_stress_allocation && !tsllvm_rt_heap_collect_explicit())
    fatal("incomplete explicit heap root set");
#endif
  if (layout == HEAP_OPAQUE)
    heap_has_opaque_allocations = true;
#if TSLLVM_HEAP_ASAN
  tsheap_page *page = heap_new_page(size ? size : 1, 1);
  page->used = 1;
  heap_record_layout(page, 0, layout);
  return page->bytes;
#else
  if (__builtin_expect(size > HEAP_SMALL_LIMIT, 0)) {
    tsheap_page *page = heap_new_page(size, 1);
    page->used = 1;
    heap_record_layout(page, 0, layout);
    return page->bytes;
  }

  // A zero-sized native payload still needs a distinct, aligned address.
  size_t index = size ? (size - 1) / HEAP_QUANTUM : 0;
  size_t stride = (index + 1) * HEAP_QUANTUM;
  tsheap_page *page = heap_current[index];
  if (__builtin_expect(!page || page->used == page->capacity, 0))
    return heap_alloc_slow(index, stride, layout);
  return heap_bump(page, stride, layout);
#endif
}

#ifdef TSLLVM_HEAP_CENSUS
RT_INLINE void *heap_alloc_census_site(size_t size, tsheap_layout layout,
                                       const char *site) {
  const char *previous_site = census_native_site;
  size_t previous_size = census_requested;
  census_native_site = site;
  census_requested = size;
  void *allocation = heap_alloc_layout(size, layout);
  census_native_site = previous_site;
  census_requested = previous_size;
  return allocation;
}
#define TSLLVM_CENSUS_STRINGIFY_(line) #line
#define TSLLVM_CENSUS_STRINGIFY(line) TSLLVM_CENSUS_STRINGIFY_(line)
#define heap_alloc_layout(size, layout)                                        \
  heap_alloc_census_site(size, layout,                                         \
                         __FILE__ ":" TSLLVM_CENSUS_STRINGIFY(__LINE__))
#endif
