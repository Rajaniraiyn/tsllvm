#ifndef TSLLVM_SCRATCH_H
#define TSLLVM_SCRATCH_H

#include <stddef.h>

// Scratch buffers are freed by the caller. Boxed values use the runtime heap.
__attribute__((visibility("hidden"), alloc_size(2))) void *
xrealloc(void *pointer, size_t size);

#endif
