#ifndef TSLLVM_SOURCE_RECORDS_H
#define TSLLVM_SOURCE_RECORDS_H

#include "tsllvm_nullability.h"
#include <stdint.h>

// Private LLVM constants have byte alignment. Both kinds of source record
// store their integer fields in little-endian order on every target.
enum {
  // Logical frame: source and enclosing function coordinates, flags,
  // WTF-8 name, terminated path and optional fatal excerpt bytes.
  TSLLVM_STACK_NAME_LENGTH = 0,
  TSLLVM_STACK_LINE = 4,
  TSLLVM_STACK_COLUMN = 8,
  TSLLVM_STACK_FLAGS = 12,
  TSLLVM_STACK_POSITION = 16,
  TSLLVM_STACK_ENCLOSING_LINE = 20,
  TSLLVM_STACK_ENCLOSING_COLUMN = 24,
  TSLLVM_STACK_EXCERPT_LENGTH = 28,
  TSLLVM_STACK_NAME = 32,
  // Fatal throw site: excerpt length followed by UTF-8 excerpt bytes.
  TSLLVM_THROW_EXCERPT_LENGTH = 0,
  TSLLVM_THROW_EXCERPT = 4,
};

enum {
  TSLLVM_STACK_ASYNC = 1,
  TSLLVM_STACK_CONSTRUCTOR = 2,
  TSLLVM_STACK_COMMONJS_ENTRY = 4,
  TSLLVM_STACK_ESM_ENTRY = 8,
  TSLLVM_STACK_STRICT = 16,
  TSLLVM_STACK_COMBINATOR = 32,
  TSLLVM_STACK_PROMISE_ALL = 64,
  TSLLVM_STACK_EVAL = 128,
  TSLLVM_STACK_EVAL_SOURCE_URL = 256,
  TSLLVM_STACK_EVAL_BUILTIN = 512,
};

static inline __attribute__((nonnull(1))) uint32_t
tsllvm_source_read_u32(const uint8_t *TSLLVM_NONNULL p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}

static inline __attribute__((nonnull(1))) void
tsllvm_source_write_u32(uint8_t *TSLLVM_NONNULL p, uint32_t value) {
  for (unsigned i = 0; i < 4; ++i)
    p[i] = (uint8_t)(value >> (8 * i));
}

#endif
