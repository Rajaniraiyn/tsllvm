#ifndef TSLLVM_SIMDUTF_H
#define TSLLVM_SIMDUTF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef TSLLVM_PRECOMPILED_RUNTIME
#define TSLLVM_SIMDUTF_LINKAGE __attribute__((weak, visibility("hidden")))
#else
#define TSLLVM_SIMDUTF_LINKAGE __attribute__((visibility("hidden")))
#endif

size_t tsllvm_simdutf_encoded_length(const uint16_t *units,
                                     size_t length) TSLLVM_SIMDUTF_LINKAGE;
size_t tsllvm_simdutf_encode(const uint16_t *units, size_t length,
                             uint8_t *bytes, size_t capacity,
                             size_t *written) TSLLVM_SIMDUTF_LINKAGE;
size_t tsllvm_simdutf_decode(const uint8_t *bytes, size_t length,
                             uint16_t *units) TSLLVM_SIMDUTF_LINKAGE;

#undef TSLLVM_SIMDUTF_LINKAGE

#ifdef __cplusplus
}
#endif

#endif
