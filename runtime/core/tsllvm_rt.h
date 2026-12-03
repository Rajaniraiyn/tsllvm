// tsllvm runtime ABI. Boxed values are 64 bits.
//
// The compiler links this runtime as LLVM bitcode with LTO, so small entry
// points (truthy, number fast paths) inline into generated code.

#ifndef TSLLVM_RT_H
#define TSLLVM_RT_H

#include "../abi/tsllvm_layout.h"
#include "tsllvm_cold_path.h"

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

uint8_t *tsllvm_rt_f64_span(tsv receiver, tsv initial, uint64_t count);

__attribute__((pure)) tsv tsllvm_rt_arg(const tsv *args, uint64_t count,
                                        uint64_t index);
tsv tsllvm_rt_unary_plus(tsv value);
tsv tsllvm_rt_number_box(double value);
__attribute__((const)) double tsllvm_rt_number_unbox(tsv value);
__attribute__((const)) int32_t tsllvm_rt_number_to_int32(double value);
__attribute__((visibility("hidden"))) double js_pow(double base,
                                                    double exponent);
RT_COLD void tsllvm_rt_throw_error(const char *kind, int64_t kind_length,
                                   const char *message, int64_t message_length);

#endif // TSLLVM_RT_H
