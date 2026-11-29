// tsllvm runtime: value encoding and the ABI the compiler targets.
//
// A value (tsv) is 64 bits. Bit patterns below TSV_TAG_SPECIAL are IEEE-754
// doubles; the compiler and runtime canonicalize every NaN they create to
// 0x7FF8000000000000 so no double ever lands in the tagged range. Above it the
// top 16 bits are a tag and the low 48 bits a payload (pointer or enum).
//
// The compiler links this runtime as LLVM bitcode with LTO, so small entry
// points (truthy, number fast paths) inline into generated code.

#ifndef TSLLVM_RT_H
#define TSLLVM_RT_H

#include <stdint.h>

typedef uint64_t tsv;

#define TSV_TAG_SPECIAL 0xFFFA000000000000ULL
#define TSV_TAG_STRING 0xFFFB000000000000ULL
#define TSV_TAG_MASK 0xFFFF000000000000ULL
#define TSV_PAYLOAD_MASK 0x0000FFFFFFFFFFFFULL

#define TSV_UNDEFINED (TSV_TAG_SPECIAL | 0)
#define TSV_NULL (TSV_TAG_SPECIAL | 1)
#define TSV_FALSE (TSV_TAG_SPECIAL | 2)
#define TSV_TRUE (TSV_TAG_SPECIAL | 3)
#define TSV_HOLE (TSV_TAG_SPECIAL | 4)

#define TSV_CANONICAL_NAN 0x7FF8000000000000ULL

/// An immutable UTF-16 string.
typedef struct tsstr {
  uint32_t len;
  uint32_t hash; // 0 = not computed
  uint16_t units[];
} tsstr;

#endif // TSLLVM_RT_H
