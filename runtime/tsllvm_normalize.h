#ifndef TSLLVM_NORMALIZE_H
#define TSLLVM_NORMALIZE_H

#include <stdbool.h>
#include <stdint.h>

enum tsllvm_normalization_form {
  TSLLVM_NFD = 0,
  TSLLVM_NFC = 1,
  TSLLVM_NFKD = 2,
  TSLLVM_NFKC = 3,
};

#if defined(TSLLVM_PRECOMPILED_RUNTIME) && !defined(TSLLVM_NORMALIZATION_IMPL)
#define TSLLVM_NORMALIZE_LINKAGE __attribute__((weak))
#else
#define TSLLVM_NORMALIZE_LINKAGE
#endif

// Returns an owned UTF-16 buffer with no terminator, or false on failure.
TSLLVM_NORMALIZE_LINKAGE bool
tsllvm_normalize_utf16(const uint16_t *input, uint32_t length,
                       enum tsllvm_normalization_form form, uint32_t limit,
                       uint16_t **output, uint32_t *output_length);

#undef TSLLVM_NORMALIZE_LINKAGE
#endif
