// Boxed value layout shared by the runtime and LLVM lowering.
#ifndef TSLLVM_VALUE_H
#define TSLLVM_VALUE_H

// Native storage for a synchronous IteratorRecord.
#define TSLLVM_ITERATOR_RECORD_WORDS 9

#include <stdint.h>

#define TSV_CANONICAL_NAN 0x7FF8000000000000ULL
#define TSV_POINTER_PAYLOAD_BITS 48
#define TSV_POINTER_MASK ((1ULL << TSV_POINTER_PAYLOAD_BITS) - 1)

#ifdef __cplusplus
static_assert(sizeof(void *) == 8 && UINTPTR_MAX == UINT64_MAX,
              "tsllvm requires a 64-bit integral pointer ABI");
#else
_Static_assert(sizeof(void *) == 8 && UINTPTR_MAX == UINT64_MAX,
               "tsllvm requires a 64-bit integral pointer ABI");
#endif

// All NaNs are canonicalized to a positive NaN, leaving negative NaN
// space for tags. Keep the first tag as the shared Number predicate bound.
#define TSV_NANBOX_FIRST_TAG 0xFFF8000000000000ULL
#define TSV_NANBOX_BIGINT TSV_NANBOX_FIRST_TAG
#define TSV_NANBOX_SMALL_BIGINT 0xFFF9000000000000ULL
#define TSV_NANBOX_SPECIAL 0xFFFA000000000000ULL
#define TSV_NANBOX_STRING 0xFFFB000000000000ULL
#define TSV_NANBOX_FUNCTION 0xFFFC000000000000ULL
#define TSV_NANBOX_ERROR 0xFFFD000000000000ULL
#define TSV_NANBOX_OBJECT 0xFFFE000000000000ULL
#define TSV_NANBOX_SYMBOL 0xFFFF000000000000ULL

// Keep signed 48-bit immediates above raw pointers and below the doubles.
#define TSV_JSC_SMALL_BIGINT (1ULL << 48)
// All canonical IEEE-754 values, including negative infinity, fit in the
// unsigned range starting at this offset after encoding.
#define TSV_JSC_DOUBLE_OFFSET (1ULL << 49)
#define TSV_JSC_SPECIAL 0x2ULL
#define TSV_JSC_HEAP_START 0x1000ULL

enum tsv_immediate {
  TSV_IMM_UNDEFINED,
  TSV_IMM_NULL,
  TSV_IMM_FALSE,
  TSV_IMM_TRUE,
  TSV_IMM_HOLE,
  TSV_IMM_EXCEPTION,
};

static inline uint64_t tsv_encode_double_bits(uint64_t bits, uint64_t offset) {
  return bits + offset;
}

#endif // TSLLVM_VALUE_H
