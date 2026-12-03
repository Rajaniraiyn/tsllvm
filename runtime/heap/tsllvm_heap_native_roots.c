#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "../abi/tsllvm_heap_roots.h"

#ifdef TSLLVM_NATIVE_STACK_ROOTS
#include <pthread.h>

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

RT_COLD bool heap_visit_native_roots(const tsheap_index *index,
                                     tsheap_root_visitor visit, void *context) {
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
