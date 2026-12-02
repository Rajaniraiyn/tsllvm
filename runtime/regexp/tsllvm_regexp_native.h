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

// Helpers come first, so a step's op is also its helper index.
enum {
#define REGEXP_STEP(name) RX_##name,
#define REGEXP_CHARACTER REGEXP_STEP
#define REGEXP_OP REGEXP_STEP
#include "../abi/tsllvm_regexp_helpers.def"
  RX_HELPER_COUNT = RX_character + 1,
};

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

enum {
#define REGEXP_EXIT(name) RX_##name,
#include "../abi/tsllvm_regexp_helpers.def"
};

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
