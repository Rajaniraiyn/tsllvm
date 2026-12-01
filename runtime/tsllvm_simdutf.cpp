#include "tsllvm_simdutf.h"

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
