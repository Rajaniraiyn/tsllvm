// Included by tsllvm_rt.c for executable builds. Allocations retain their
// addresses for the lifetime of a page.
enum {
  HEAP_PAGE_BYTES = 16 * 1024,
  HEAP_QUANTUM = _Alignof(max_align_t),
  HEAP_SMALL_LIMIT = 256,
  HEAP_SIZE_CLASSES = HEAP_SMALL_LIMIT / HEAP_QUANTUM,
};

_Static_assert(HEAP_SMALL_LIMIT % HEAP_QUANTUM == 0,
               "heap size classes must preserve payload alignment");

typedef enum {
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
} tsheap_layout;

typedef struct tsheap_page {
  struct tsheap_page *next;
  size_t stride;
  size_t used;
  size_t capacity;
  unsigned char *layouts;
  _Alignas(max_align_t) unsigned char bytes[];
} tsheap_page;

// Each executable has one mutator. Keep its allocator state thread-local so
// the allocation hot path needs no synchronization.
static _Thread_local tsheap_page *heap_pages;
static _Thread_local tsheap_page *heap_current[HEAP_SIZE_CLASSES];

static RT_COLD tsheap_page *heap_new_page(size_t stride, size_t capacity) {
  if (stride > (SIZE_MAX - sizeof(tsheap_page) - capacity) / capacity)
    fatal("out of memory");
  size_t bytes = capacity * stride;
  tsheap_page *page = malloc(sizeof *page + bytes + capacity);
  if (!page)
    fatal("out of memory");
  uintptr_t start = (uintptr_t)page->bytes;
  if (start > TSV_POINTER_MASK || bytes - 1 > TSV_POINTER_MASK - start)
    fatal("heap pointer outside the 48-bit value payload");
#if TSV_USE_JSC
  if (start < TSV_JSC_HEAP_START)
    fatal("heap pointer in the immediate value range");
#endif
  *page = (tsheap_page){.next = heap_pages,
                        .stride = stride,
                        .capacity = capacity,
                        .layouts = page->bytes + bytes};
  heap_pages = page;
  return page;
}

static RT_COLD tsheap_page *heap_grow(size_t index, size_t stride) {
  size_t slots = (HEAP_PAGE_BYTES - sizeof(tsheap_page)) / (stride + 1);
  tsheap_page *page = heap_new_page(stride, slots);
  heap_current[index] = page;
  return page;
}

RT_INLINE void *heap_alloc_layout(size_t size, tsheap_layout layout) {
  if (__builtin_expect(size > HEAP_SMALL_LIMIT, 0)) {
    tsheap_page *page = heap_new_page(size, 1);
    page->used = 1;
    *page->layouts = (unsigned char)layout;
    return page->bytes;
  }

  // A zero-sized native payload still needs a distinct, aligned address.
  size_t index = size ? (size - 1) / HEAP_QUANTUM : 0;
  size_t stride = (index + 1) * HEAP_QUANTUM;
  tsheap_page *page = heap_current[index];
  if (__builtin_expect(!page || page->used == page->capacity, 0))
    page = heap_grow(index, stride);
  void *result = page->bytes + page->used * stride;
  page->layouts[page->used++] = (unsigned char)layout;
  return result;
}

RT_INLINE void *heap_alloc(size_t size) {
  return heap_alloc_layout(size, HEAP_OPAQUE);
}
