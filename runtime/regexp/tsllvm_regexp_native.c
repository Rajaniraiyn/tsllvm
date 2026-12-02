// Target-native emission for the shared matcher CFG. Pattern bytes reach this
// file only as immediates and read-only character ranges.
#include "tsllvm_regexp_native.h"

#if TSLLVM_REGEXP_NATIVE_SUPPORTED
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

// src/native.rs asserts the same layouts for its #[repr(C)] mirrors.
#define RX_LAYOUT(cond) _Static_assert(cond, "RegExp emitter ABI drift")
RX_LAYOUT(sizeof(tsllvm_rx_operand) == 16 && sizeof(tsllvm_rx_case) == 16);
RX_LAYOUT(offsetof(tsllvm_rx_instruction, a) == 8 &&
          offsetof(tsllvm_rx_instruction, b) == 24);
RX_LAYOUT(offsetof(tsllvm_rx_instruction, ranges) == 40 &&
          sizeof(tsllvm_rx_instruction) == 56);
RX_LAYOUT(offsetof(tsllvm_rx_exit, value) == 8 &&
          offsetof(tsllvm_rx_exit, target) == 24);
RX_LAYOUT(offsetof(tsllvm_rx_exit, cases) == 40 &&
          sizeof(tsllvm_rx_exit) == 56);
RX_LAYOUT(offsetof(tsllvm_rx_block, exit) == 16 &&
          sizeof(tsllvm_rx_block) == 72);
#undef RX_LAYOUT

// The bound fits the signed branch displacement of both backends. It also
// bounds the amount of writable memory held by one compilation.
#define RX_IMAGE_LIMIT (64u * 1024 * 1024)
#define RX_LOCAL_LIMIT 256

typedef struct {
  uint8_t *image;
  size_t pc, data, slots;
  size_t text_limit, image_limit;
  size_t *labels;
  const uintptr_t *helpers;
  bool failed;
} rx_emitter;

typedef enum { RX_EQ, RX_NE, RX_LO, RX_HS, RX_HI } rx_condition;
enum { RX_RESULT, RX_SECOND, RX_THIRD, RX_FOURTH };

static void rx_put(rx_emitter *out, uint32_t value, unsigned size) {
  if (size > out->text_limit - out->pc) {
    out->failed = true;
    return;
  }
  if (out->image)
    for (unsigned i = 0; i < size; ++i)
      out->image[out->pc + i] = (uint8_t)(value >> (i * 8));
  out->pc += size;
}

static void rx_rewrite32(rx_emitter *out, size_t at, uint32_t word) {
  if (out->image && at <= out->pc && out->pc - at >= 4)
    for (unsigned i = 0; i < 4; ++i)
      out->image[at + i] = (uint8_t)(word >> (i * 8));
}

#ifdef __x86_64__
#include "tsllvm_regexp_x86_64.inc"
#else
#include "tsllvm_regexp_aarch64.inc"
#endif

static void rx_operand(rx_emitter *out, unsigned reg, tsllvm_rx_operand value) {
  if (value.slot == SIZE_MAX)
    rx_constant(out, reg, value.immediate);
  else
    rx_load(out, reg, value.slot);
}

static void rx_jump_to(rx_emitter *out, size_t label) {
  size_t patch = rx_jump(out);
  rx_fix_jump(out, patch, out->labels[label]);
}

static void rx_branch_to(rx_emitter *out, rx_condition condition,
                         size_t label) {
  size_t patch = rx_branch(out, condition);
  rx_fix_jump(out, patch, out->labels[label]);
}

// Cases are sorted by unsigned selector. A balanced branch tree keeps the
// failure continuation and Unicode string-trie dispatch logarithmic.
static void rx_switch(rx_emitter *out, const tsllvm_rx_case *cases,
                      size_t count, size_t fallback) {
  if (out->failed)
    return;
  if (!count) {
    rx_jump_to(out, fallback);
    return;
  }
  size_t middle = count / 2;
  rx_constant(out, RX_SECOND, cases[middle].value);
  rx_compare(out);
  rx_branch_to(out, RX_EQ, cases[middle].target);
  if (count == 1) {
    rx_jump_to(out, fallback);
    return;
  }
  size_t above = rx_branch(out, RX_HI);
  rx_switch(out, cases, middle, fallback);
  rx_fix_jump(out, above, out->pc);
  rx_switch(out, cases + middle + 1, count - middle - 1, fallback);
}

static void rx_instruction(rx_emitter *out, const tsllvm_rx_instruction *op) {
  if (op->op == RX_character) {
    if (op->range_count > (out->image_limit - out->data) / 8) {
      out->failed = true;
      return;
    }
    size_t size = op->range_count * 8;
    if (out->image)
      memcpy(out->image + out->data, op->ranges, size);
    rx_constant(out, RX_SECOND, (uintptr_t)out->image + out->data);
    rx_constant(out, RX_THIRD, op->range_count);
    rx_constant(out, RX_FOURTH, op->a.immediate);
    rx_call(out, out->helpers[RX_character]);
    out->data += size;
    return;
  }
  if (op->op < RX_character) {
    rx_operand(out, RX_SECOND, op->a);
    rx_operand(out, RX_THIRD, op->b);
    rx_call(out, out->helpers[op->op]);
    return;
  }
  rx_operand(out, RX_RESULT, op->a);
  rx_operand(out, RX_SECOND, op->b);
  switch (op->op) {
  case RX_NOT_EQUAL:
  case RX_LESS:
  case RX_AT_LEAST:
    rx_compare(out);
    rx_set_result(out, op->op == RX_NOT_EQUAL ? RX_NE
                       : op->op == RX_LESS    ? RX_LO
                                              : RX_HS);
    break;
  case RX_ADD:
    rx_add(out);
    break;
  case RX_OR:
    rx_or(out);
    break;
  }
}

static void rx_block(rx_emitter *out, const tsllvm_rx_block *block) {
  for (size_t index = 0; index < block->count && !out->failed; ++index) {
    rx_instruction(out, &block->instructions[index]);
    rx_store(out, index);
  }
  if (out->failed)
    return;
  const tsllvm_rx_exit *exit = &block->exit;
  switch (exit->op) {
  case RX_RETURN:
    rx_operand(out, RX_RESULT, exit->value);
    rx_return(out);
    break;
  case RX_JUMP:
    rx_jump_to(out, exit->target);
    break;
  case RX_BRANCH:
    rx_operand(out, RX_RESULT, exit->value);
    rx_constant(out, RX_SECOND, 0);
    rx_compare(out);
    rx_branch_to(out, RX_NE, exit->target);
    rx_jump_to(out, exit->otherwise);
    break;
  case RX_SWITCH:
    rx_operand(out, RX_RESULT, exit->value);
    rx_switch(out, exit->cases, exit->case_count, exit->otherwise);
    break;
  }
}

static void rx_emit(rx_emitter *out, const tsllvm_rx_block *blocks,
                    size_t count, size_t entry) {
  rx_prologue(out);
  rx_jump_to(out, entry);
  for (size_t i = 0; i < count && !out->failed; ++i) {
    if (!out->image)
      out->labels[i] = out->pc;
    rx_block(out, &blocks[i]);
  }
}

uintptr_t tsllvm_regexp_emit_native(const tsllvm_rx_block *blocks, size_t count,
                                    size_t entry, const uintptr_t *helpers,
                                    size_t helper_count) {
  if (!count || count > RX_IMAGE_LIMIT / sizeof(size_t) ||
      helper_count != RX_HELPER_COUNT)
    return 0;
  size_t slots = 0;
  for (size_t i = 0; i < count; ++i)
    if (blocks[i].count > slots)
      slots = blocks[i].count;
  if (slots > RX_LOCAL_LIMIT)
    return 0;
  size_t *labels = calloc(count, sizeof *labels);
  if (!labels)
    return 0;
  rx_emitter sizing = {.slots = slots,
                       .text_limit = RX_IMAGE_LIMIT,
                       .image_limit = RX_IMAGE_LIMIT,
                       .labels = labels,
                       .helpers = helpers};
  rx_emit(&sizing, blocks, count, entry);
  size_t size = sizing.pc + sizing.data;
  if (sizing.failed || size > RX_IMAGE_LIMIT) {
    free(labels);
    return 0;
  }
  uint8_t *image = mmap(NULL, size, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (image == MAP_FAILED) {
    free(labels);
    return 0;
  }
  rx_emitter out = {.image = image,
                    .data = sizing.pc,
                    .slots = slots,
                    .text_limit = sizing.pc,
                    .image_limit = size,
                    .labels = labels,
                    .helpers = helpers};
  rx_emit(&out, blocks, count, entry);
  free(labels);
  if (!out.failed && out.pc == sizing.pc && out.data == size) {
    __builtin___clear_cache((char *)image, (char *)image + out.pc);
    if (mprotect(image, size, PROT_READ | PROT_EXEC) == 0)
      return (uintptr_t)image;
  }
  munmap(image, size);
  return 0;
}
#endif
