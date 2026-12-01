#ifndef TSLLVM_SIMDUTF_H
#define TSLLVM_SIMDUTF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

size_t tsllvm_simdutf_encoded_length(const uint16_t *units, size_t length);
size_t tsllvm_simdutf_encode(const uint16_t *units, size_t length,
                             uint8_t *bytes, size_t capacity, size_t *written);

#ifdef __cplusplus
}
#endif

#endif
