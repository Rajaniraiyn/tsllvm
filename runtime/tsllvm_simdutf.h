#ifndef TSLLVM_SIMDUTF_H
#define TSLLVM_SIMDUTF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef TSLLVM_PRECOMPILED_RUNTIME
#define TSLLVM_SIMDUTF_LINKAGE __attribute__((weak))
#else
#define TSLLVM_SIMDUTF_LINKAGE
#endif

TSLLVM_SIMDUTF_LINKAGE
    size_t tsllvm_simdutf_encoded_length(const uint16_t *units, size_t length);
TSLLVM_SIMDUTF_LINKAGE size_t tsllvm_simdutf_encode(const uint16_t *units,
                                                    size_t length,
                                                    uint8_t *bytes,
                                                    size_t capacity,
                                                    size_t *written);

#undef TSLLVM_SIMDUTF_LINKAGE

#ifdef __cplusplus
}
#endif

#endif
