// tsllvm runtime ABI. Boxed values are 64 bits.
//
// The compiler links this runtime as LLVM bitcode with LTO, so small entry
// points (truthy, number fast paths) inline into generated code.

#ifndef TSLLVM_RT_H
#define TSLLVM_RT_H

#include "tsllvm_value.h"

typedef uint64_t tsv;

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

typedef enum {
  TSV_HEAP_STRING,
  TSV_HEAP_FUNCTION,
  TSV_HEAP_ERROR,
  TSV_HEAP_OBJECT,
  TSV_HEAP_ARRAY,
  TSV_HEAP_SYMBOL,
  TSV_HEAP_REGEXP,
  TSV_HEAP_REGEXP_ITERATOR,
  TSV_HEAP_NATIVE_ITERATOR,
  TSV_HEAP_GENERATOR,
  TSV_HEAP_BIGINT,
  TSV_HEAP_COLLECTION,
  TSV_HEAP_COLLECTION_ITERATOR,
  TSV_HEAP_BUFFER,
  TSV_HEAP_DATA_VIEW,
  TSV_HEAP_TYPED_ARRAY,
  TSV_HEAP_PROMISE,
  TSV_HEAP_TIMER,
  TSV_HEAP_DATE,
  TSV_HEAP_ASYNC_GENERATOR,
  TSV_HEAP_WRAPPED_ITERATOR,
  TSV_HEAP_ITERATOR_HELPER,
  TSV_HEAP_PROXY,
  TSV_HEAP_CALLABLE_PROXY
} tsheapkind;

typedef struct {
  int32_t rc;
  uint32_t shape_id;
  uint32_t kind;
} tsheapheader;

typedef struct tsstr_buffer tsstr_buffer;

/// An immutable view of a contiguous UTF-16 prefix.
typedef struct tsstr {
  tsheapheader header;
  uint32_t len;
  uint16_t *units;
  tsstr_buffer *buffer;
} tsstr;

uint8_t *tsllvm_rt_f64_span(tsv receiver, tsv initial, uint64_t count);

#endif // TSLLVM_RT_H
