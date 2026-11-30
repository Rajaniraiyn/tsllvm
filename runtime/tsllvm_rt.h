// tsllvm runtime ABI. Boxed values are 64 bits.
//
// The compiler links this runtime as LLVM bitcode with LTO, so small entry
// points (truthy, number fast paths) inline into generated code.

#ifndef TSLLVM_RT_H
#define TSLLVM_RT_H

#include "tsllvm_layout.h"

#if TSV_USE_JSC
#define TSV_SPECIAL_BASE TSV_JSC_SPECIAL
#define TSV_DOUBLE_OFFSET TSV_JSC_DOUBLE_OFFSET
#else
#define TSV_SPECIAL_BASE TSV_NANBOX_SPECIAL
#define TSV_DOUBLE_OFFSET 0ULL
#endif

#define TSV_UNDEFINED (TSV_SPECIAL_BASE + TSV_IMM_UNDEFINED)
#define TSV_NULL (TSV_SPECIAL_BASE + TSV_IMM_NULL)
#define TSV_FALSE (TSV_SPECIAL_BASE + TSV_IMM_FALSE)
#define TSV_TRUE (TSV_SPECIAL_BASE + TSV_IMM_TRUE)
#define TSV_HOLE (TSV_SPECIAL_BASE + TSV_IMM_HOLE)
#define TSV_EXCEPTION (TSV_SPECIAL_BASE + TSV_IMM_EXCEPTION)

typedef struct tsstr_buffer tsstr_buffer;

/// An immutable view of a contiguous UTF-16 prefix.
struct tsstr {
  tsheapheader header;
  uint32_t len;
  uint16_t *units;
  tsstr_buffer *buffer;
};

uint8_t *tsllvm_rt_f64_span(tsv receiver, tsv initial, uint64_t count);

#endif // TSLLVM_RT_H
