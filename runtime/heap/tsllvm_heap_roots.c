// Included after the heap allocator. The index is built once for a root walk,
// leaving ordinary allocation free of address indexing.
#include "../abi/tsllvm_heap_roots.h"

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
#include <pthread.h>
#define TSLLVM_PUBLISHED_HEAP_ROOTS 1
#define TSLLVM_NATIVE_STACK_ROOTS 1
#elif defined(__APPLE__) && defined(__aarch64__) && TARGET_OS_OSX
#define TSLLVM_PUBLISHED_HEAP_ROOTS 1
#endif

typedef struct {
  tsheap_page **pages;
  size_t count;
} tsheap_index;

typedef struct {
  tsheap_page *page;
  size_t offset;
} tsheap_slot;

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
static tsheap_slot heap_lookup(const tsheap_index *index, uintptr_t address) {
  if (address > TSV_POINTER_MASK)
    return (tsheap_slot){0};

  size_t low = 0, high = index->count;
  while (low < high) {
    size_t middle = low + (high - low) / 2;
    tsheap_page *page = index->pages[middle];
    uintptr_t start = (uintptr_t)page->bytes;
    if (address < start) {
      high = middle;
    } else if (address - start >= page->used * page->stride) {
      low = middle + 1;
    } else {
      size_t offset = (address - start) / page->stride;
      return page->layouts[offset] == HEAP_FREE ? (tsheap_slot){0}
                                                : (tsheap_slot){page, offset};
    }
  }
  return (tsheap_slot){0};
}

static void *heap_slot_base(tsheap_slot slot) {
  return slot.page->bytes + slot.offset * slot.page->stride;
}

static unsigned char *heap_slot_layout(tsheap_slot slot) {
  return &slot.page->layouts[slot.offset];
}

static uintptr_t heap_unbox_root(tsv word) {
#if !TSV_USE_JSC
  uint64_t tag = word & ~TSV_POINTER_MASK;
  return tag == TSV_NANBOX_BIGINT || tag >= TSV_NANBOX_STRING
             ? word & TSV_POINTER_MASK
             : 0;
#else
  return word >= TSV_JSC_HEAP_START && word <= TSV_POINTER_MASK ? word : 0;
#endif
}

static void heap_visit_address(const tsheap_index *index, uintptr_t address,
                               tsheap_root_visitor visit, void *context) {
  tsheap_slot slot = heap_lookup(index, address);
  if (slot.page)
    visit(heap_slot_base(slot), context);
}

static _Thread_local tsheap_roots *heap_roots;

#ifdef TSLLVM_PUBLISHED_HEAP_ROOTS
typedef const uint64_t *const *(*tsheap_program_roots_fn)(uint64_t *boxed,
                                                          uint64_t *count);
#ifdef __APPLE__
// Whole-bitcode linking binds the generated root table into this slot.
RT_HIDDEN tsheap_program_roots_fn tsllvm_rt_program_heap_roots;
#else
// ELF weak lookup also supports linking the precompiled runtime object.
extern const uint64_t *const *tsjs_heap_roots(uint64_t *boxed, uint64_t *count)
    __attribute__((weak));
#endif

static tsheap_program_roots_fn heap_program_roots(void) {
#ifdef __APPLE__
  return tsllvm_rt_program_heap_roots;
#else
  return tsjs_heap_roots;
#endif
}

static void heap_visit_program_roots(const tsheap_index *index,
                                     tsheap_root_visitor visit, void *context) {
  tsheap_program_roots_fn roots = heap_program_roots();
  if (!roots)
    return;
  uint64_t boxed, count;
  const uint64_t *const *slots = roots(&boxed, &count);
  for (uint64_t i = 0; i < count; ++i) {
    uint64_t word = *slots[i];
    heap_visit_address(index, i < boxed ? heap_unbox_root(word) : word, visit,
                       context);
  }
}
#endif

void tsllvm_rt_heap_push_roots(tsheap_roots *range, const void *slots,
                               size_t count, tsheap_root_rep representation) {
  *range = (tsheap_roots){heap_roots, slots, count, representation};
  heap_roots = range;
}

void tsllvm_rt_heap_pop_roots(tsheap_roots *range) {
  if (heap_roots != range)
    fatal("heap root ranges must be popped in reverse order");
  heap_roots = range->previous;
}

void tsllvm_rt_heap_push_frame(tsheap_frame_roots *frame, const uint64_t *slots,
                               uint64_t boxed, uint64_t raw) {
  tsllvm_rt_heap_push_roots(&frame->boxed, slots, boxed, HEAP_ROOT_BOXED);
  tsllvm_rt_heap_push_roots(&frame->raw, raw ? slots + boxed : NULL, raw,
                            HEAP_ROOT_RAW);
}

void tsllvm_rt_heap_pop_frame(tsheap_frame_roots *frame) {
  tsllvm_rt_heap_pop_roots(&frame->raw);
  tsllvm_rt_heap_pop_roots(&frame->boxed);
}

static void heap_visit_explicit_roots(const tsheap_index *index,
                                      tsheap_root_visitor visit,
                                      void *context) {
  heap_visit_address(index, heap_unbox_root(pending_exception), visit, context);
#ifdef TSLLVM_PUBLISHED_HEAP_ROOTS
  heap_visit_program_roots(index, visit, context);
#endif
  for (const tsheap_roots *range = heap_roots; range; range = range->previous) {
    const unsigned char *slots = range->slots;
    for (size_t i = 0; i < range->count; ++i) {
      uint64_t word;
      memcpy(&word, slots + i * sizeof word, sizeof word);
      uintptr_t address = range->representation == HEAP_ROOT_BOXED
                              ? heap_unbox_root(word)
                              : word;
      heap_visit_address(index, address, visit, context);
    }
  }
}

#ifdef TSLLVM_NATIVE_STACK_ROOTS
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

static void heap_visit_native_word(const tsheap_index *index, uint64_t word,
                                   tsheap_root_visitor visit, void *context) {
  heap_visit_address(index,
                     word <= TSV_POINTER_MASK ? word : heap_unbox_root(word),
                     visit, context);
}

static RT_COLD bool heap_visit_native_roots(const tsheap_index *index,
                                            tsheap_root_visitor visit,
                                            void *context) {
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

  heap_visit_native_word(index, frame, visit, context);
  for (; top - cursor >= sizeof(uint64_t); cursor += sizeof(uint64_t)) {
    uint64_t word;
    // Read the mapped stack by address, independently of C object boundaries.
#if defined(__x86_64__)
    __asm__ volatile("mov (%1), %0" : "=r"(word) : "r"(cursor) : "memory");
#else
    __asm__ volatile("ldr %0, [%1]" : "=r"(word) : "r"(cursor) : "memory");
#endif
    heap_visit_native_word(index, word, visit, context);
  }
  return true;
}
#endif

static bool heap_visit_roots(const tsheap_index *index,
                             tsheap_root_visitor visit, void *context) {
  heap_visit_explicit_roots(index, visit, context);
#ifdef TSLLVM_NATIVE_STACK_ROOTS
  return heap_visit_native_roots(index, visit, context);
#else
  return false;
#endif
}

RT_COLD bool tsllvm_rt_visit_heap_roots(tsheap_root_visitor visit,
                                        void *context) {
  tsheap_index index = heap_index();
  bool complete = heap_visit_roots(&index, visit, context);
  free(index.pages);
  return complete;
}
