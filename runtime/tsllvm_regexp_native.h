#ifndef TSLLVM_REGEXP_NATIVE_H
#define TSLLVM_REGEXP_NATIVE_H

#include "tsllvm_regexp_jit.h"

#if !defined(TSLLVM_CONSOLE_COMPILER) && defined(__linux__) &&                 \
    (defined(__x86_64__) || defined(__aarch64__))
#define TSLLVM_REGEXP_NATIVE_SUPPORTED 1
#else
#define TSLLVM_REGEXP_NATIVE_SUPPORTED 0
#endif

// Private ABI between the pattern compiler and the target-native emitter.
// Operands address earlier results in the same block or carry an immediate.
typedef struct {
  uint64_t immediate;
  size_t slot;
} tsllvm_rx_operand;

enum {
  RX_GET,
  RX_SET,
  RX_CLEAR,
  RX_DEPTH,
  RX_TRUNCATE,
  RX_PUSH,
  RX_POP,
  RX_VISIT,
  RX_READ,
  RX_ASSERT,
  RX_REFERENCE,
  RX_CHARACTER,
  RX_NOT_EQUAL,
  RX_LESS,
  RX_AT_LEAST,
  RX_OR,
  RX_ADD,
};

enum {
#define REGEXP_STEP(name) RX_HELPER_##name,
#define REGEXP_CHARACTER REGEXP_STEP
#include "tsllvm_regexp_helpers.def"
#undef REGEXP_CHARACTER
#undef REGEXP_STEP
  RX_HELPER_COUNT,
};

static inline unsigned tsllvm_rx_step_helper(uint32_t op) {
  static const uint8_t helpers[] = {
      RX_HELPER_get,    RX_HELPER_set,       RX_HELPER_clear,
      RX_HELPER_depth,  RX_HELPER_truncate,  RX_HELPER_push,
      RX_HELPER_pop,    RX_HELPER_visit,     RX_HELPER_read,
      RX_HELPER_assert, RX_HELPER_reference,
  };
  return helpers[op];
}

typedef struct {
  uint32_t op;
  tsllvm_rx_operand a, b;
  const uint8_t *ranges;
  size_t range_count;
} tsllvm_rx_instruction;

typedef struct {
  uint64_t value;
  size_t target;
} tsllvm_rx_case;

enum { RX_RETURN, RX_JUMP, RX_BRANCH, RX_SWITCH };

typedef struct {
  uint32_t op;
  tsllvm_rx_operand value;
  size_t target, otherwise;
  const tsllvm_rx_case *cases;
  size_t case_count;
} tsllvm_rx_exit;

typedef struct {
  const tsllvm_rx_instruction *instructions;
  size_t count;
  tsllvm_rx_exit exit;
} tsllvm_rx_block;

typedef uintptr_t tsllvm_rx_emitter(const tsllvm_rx_block *blocks, size_t count,
                                    size_t entry, const uintptr_t *helpers,
                                    size_t helper_count);

tsllvm_rx_emitter tsllvm_regexp_emit_native;
int tsllvm_regexp_compile_native(const uint16_t *source, size_t length,
                                 uint8_t flags, const uintptr_t *helpers,
                                 size_t helper_count, tsllvm_rx_emitter *emit,
                                 tsllvm_regexp_jit_result *out);

int tsllvm_regexp_compile_linked(const uint16_t *source, size_t length,
                                 uint8_t flags, const uintptr_t *helpers,
                                 size_t helper_count,
                                 tsllvm_regexp_jit_result *out);

#endif
