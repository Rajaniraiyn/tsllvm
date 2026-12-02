#ifndef TSLLVM_REGEXP_JIT_H
#define TSLLVM_REGEXP_JIT_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
  uintptr_t matcher;
  const char *names;
  size_t registers, captures, states;
  const uint8_t *error;
  size_t error_len;
} tsllvm_regexp_jit_result;

enum {
  TSLLVM_REGEXP_JIT_OK,
  TSLLVM_REGEXP_JIT_SYNTAX,
  TSLLVM_REGEXP_JIT_ERROR,
};

typedef int tsllvm_regexp_compiler(const uint16_t *source, size_t length,
                                   uint8_t flags, const uintptr_t *helpers,
                                   size_t helper_count,
                                   tsllvm_regexp_jit_result *out);

#endif
