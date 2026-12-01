#include "tsllvm_simdutf.h"

// Use one implementation supported by the bitcode's target. Lazy library
// initialization lets internalization discard the unused dispatch API.
#define SIMDUTF_IMPLEMENTATION_ICELAKE 0
#define SIMDUTF_IMPLEMENTATION_HASWELL 0
#define SIMDUTF_IMPLEMENTATION_WESTMERE 0
#define SIMDUTF_IMPLEMENTATION_PPC64 0
#define SIMDUTF_IMPLEMENTATION_RVV 0
#define SIMDUTF_IMPLEMENTATION_LSX 0
#define SIMDUTF_IMPLEMENTATION_LASX 0
#if defined(__aarch64__) && defined(__ARM_NEON)
#define SIMDUTF_IMPLEMENTATION_ARM64 1
#define SIMDUTF_IMPLEMENTATION_FALLBACK 0
#else
#define SIMDUTF_IMPLEMENTATION_ARM64 0
#define SIMDUTF_IMPLEMENTATION_FALLBACK 1
#endif
#define SIMDUTF_USE_STATIC_INITIALIZATION 0
#include "simdutf.cpp"

size_t tsllvm_simdutf_encoded_length(const uint16_t *units, size_t length) {
  return simdutf::utf8_length_from_utf16_with_replacement(
             reinterpret_cast<const char16_t *>(units), length)
      .count;
}

size_t tsllvm_simdutf_encode(const uint16_t *units, size_t length,
                             uint8_t *bytes, size_t capacity, size_t *written) {
  const auto result = simdutf::convert_utf16_to_utf8_with_replacement_safe(
      reinterpret_cast<const char16_t *>(units), length,
      reinterpret_cast<char *>(bytes), capacity);
  *written = result.output_count;
  return result.input_count;
}

size_t tsllvm_simdutf_decode(const uint8_t *bytes, size_t length,
                             uint16_t *units) {
  return simdutf::convert_utf8_to_utf16(reinterpret_cast<const char *>(bytes),
                                        length,
                                        reinterpret_cast<char16_t *>(units));
}
