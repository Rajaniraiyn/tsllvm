// Included after the heap allocator. The index is built once for a root walk,
// leaving ordinary allocation free of address indexing.
typedef void (*tsheap_root_visitor)(void *owner, void *context);

#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
#include <pthread.h>

typedef struct {
  tsheap_page **pages;
  size_t count;
} tsheap_index;

static int heap_compare_pages(const void *left, const void *right) {
  tsheap_page *const *a = left;
  tsheap_page *const *b = right;
  uintptr_t x = (uintptr_t)(*a)->bytes;
  uintptr_t y = (uintptr_t)(*b)->bytes;
  return (x > y) - (x < y);
}

static tsheap_index heap_index(void) {
  size_t count = 0;
  for (tsheap_page *page = heap_pages; page; page = page->next)
    ++count;
  if (!count)
    return (tsheap_index){0};

  tsheap_page **pages = xrealloc(NULL, count * sizeof *pages);
  size_t i = 0;
  for (tsheap_page *page = heap_pages; page; page = page->next)
    pages[i++] = page;
  qsort(pages, count, sizeof *pages, heap_compare_pages);
  return (tsheap_index){pages, count};
}

// Accept raw addresses as well as boxed references. Resolve interior addresses
// to their owning allocation without dereferencing any candidate word.
static void *heap_owner(const tsheap_index *index, uint64_t word) {
#if !TSV_USE_JSC
  uint64_t tag = word & ~TSV_POINTER_MASK;
  if (tag == TSV_NANBOX_BIGINT || tag >= TSV_NANBOX_STRING)
    word &= TSV_POINTER_MASK;
#endif
  if (word > TSV_POINTER_MASK)
    return NULL;

  size_t low = 0, high = index->count;
  while (low < high) {
    size_t middle = low + (high - low) / 2;
    const tsheap_page *page = index->pages[middle];
    uintptr_t start = (uintptr_t)page->bytes;
    if (word < start) {
      high = middle;
    } else if (word - start >= page->used) {
      low = middle + 1;
    } else {
      return (void *)(start + (word - start) / page->stride * page->stride);
    }
  }
  return NULL;
}

static bool heap_stack_bounds(uintptr_t *bottom, uintptr_t *top) {
  pthread_attr_t attrs;
  if (pthread_getattr_np(pthread_self(), &attrs))
    return false;
  void *base;
  size_t size;
  int error = pthread_attr_getstack(&attrs, &base, &size);
  pthread_attr_destroy(&attrs);
  if (error || size > UINTPTR_MAX - (uintptr_t)base)
    return false;
  *bottom = (uintptr_t)base;
  *top = *bottom + size;
  return true;
}

static void heap_visit_word(const tsheap_index *index, uint64_t word,
                            tsheap_root_visitor visit, void *context) {
  void *owner = heap_owner(index, word);
  if (owner)
    visit(owner, context);
}
#endif

// Visit addresses found in the active stack and callee-saved register spill
// slots. The visitor must not allocate or reenter JS. False means this call
// could not enumerate the stack and collection must leave the heap intact.
RT_COLD bool tsllvm_rt_visit_native_roots(tsheap_root_visitor visit,
                                          void *context) {
#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
  uintptr_t cursor, frame;
#if defined(__x86_64__)
  // These clobbers force prologue saves even when the compiler would not
  // otherwise use the registers. RBP is either saved or read explicitly.
  __asm__ volatile("mov %%rbp, %1\n\tmov %%rsp, %0"
                   : "=r"(cursor), "=r"(frame)
                   :
                   : "rbx", "r12", "r13", "r14", "r15", "memory");
#else
  __asm__ volatile("mov %1, x29\n\tmov %0, sp"
                   : "=r"(cursor), "=r"(frame)
                   :
                   : "x19", "x20", "x21", "x22", "x23", "x24", "x25", "x26",
                     "x27", "x28", "v8", "v9", "v10", "v11", "v12", "v13",
                     "v14", "v15", "memory");
#endif
  uintptr_t bottom, top;
  if (!heap_stack_bounds(&bottom, &top) || cursor < bottom || cursor >= top)
    return false;

  tsheap_index index = heap_index();
  heap_visit_word(&index, frame, visit, context);
  for (; top - cursor >= sizeof(uint64_t); cursor += sizeof(uint64_t)) {
    uint64_t word;
    // Read the mapped stack by address, independently of C object boundaries.
#if defined(__x86_64__)
    __asm__ volatile("mov (%1), %0" : "=r"(word) : "r"(cursor) : "memory");
#else
    __asm__ volatile("ldr %0, [%1]" : "=r"(word) : "r"(cursor) : "memory");
#endif
    heap_visit_word(&index, word, visit, context);
  }
  free(index.pages);
  return true;
#else
  (void)visit;
  (void)context;
  return false;
#endif
}
