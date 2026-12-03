#include "tsllvm_utf8.h"

// Decode UTF-8 with replacement of each maximal malformed prefix.
uint32_t decode_utf8_units(const uint8_t *bytes, size_t length, uint16_t *units,
                           bool fatal_input) {
  uint32_t written = 0;
  for (size_t i = 0; i < length;) {
    uint8_t lead = bytes[i++];
    if (lead < 0x80) {
      units[written++] = lead;
      continue;
    }
    unsigned remaining;
    uint32_t codepoint;
    uint8_t min = 0x80, max = 0xBF;
    if (lead >= 0xC2 && lead <= 0xDF) {
      remaining = 1;
      codepoint = lead & 0x1F;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
      remaining = 2;
      codepoint = lead & 0x0F;
      if (lead == 0xE0)
        min = 0xA0;
      if (lead == 0xED)
        max = 0x9F;
    } else if (lead >= 0xF0 && lead <= 0xF4) {
      remaining = 3;
      codepoint = lead & 0x07;
      if (lead == 0xF0)
        min = 0x90;
      if (lead == 0xF4)
        max = 0x8F;
    } else {
      if (fatal_input)
        return 0;
      units[written++] = 0xFFFD;
      continue;
    }
    // A malformed sequence consumes only its valid prefix.
    while (remaining && i < length && bytes[i] >= min && bytes[i] <= max) {
      codepoint = (codepoint << 6) | (bytes[i++] & 0x3F);
      min = 0x80;
      max = 0xBF;
      --remaining;
    }
    if (remaining) {
      if (fatal_input)
        return 0;
      units[written++] = 0xFFFD;
    } else if (codepoint < 0x10000) {
      units[written++] = (uint16_t)codepoint;
    } else {
      codepoint -= 0x10000;
      units[written++] = (uint16_t)(0xD800 + (codepoint >> 10));
      units[written++] = (uint16_t)(0xDC00 + (codepoint & 0x3FF));
    }
  }
  return written;
}

size_t encode_units(const uint16_t *units, size_t len, char *bytes,
                    bool replace_surrogates) {
  size_t k = 0;
  for (size_t i = 0; i < len; i++) {
    uint32_t c = units[i];
    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < len && units[i + 1] >= 0xDC00 &&
        units[i + 1] <= 0xDFFF) {
      c = 0x10000 + ((c - 0xD800) << 10) + (units[++i] - 0xDC00);
    } else if (replace_surrogates && c >= 0xD800 && c <= 0xDFFF) {
      c = 0xFFFD;
    }
    if (c < 0x80) {
      bytes[k++] = (char)c;
    } else if (c < 0x800) {
      bytes[k++] = (char)(0xC0 | (c >> 6));
      bytes[k++] = (char)(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      bytes[k++] = (char)(0xE0 | (c >> 12));
      bytes[k++] = (char)(0x80 | ((c >> 6) & 0x3F));
      bytes[k++] = (char)(0x80 | (c & 0x3F));
    } else {
      bytes[k++] = (char)(0xF0 | (c >> 18));
      bytes[k++] = (char)(0x80 | ((c >> 12) & 0x3F));
      bytes[k++] = (char)(0x80 | ((c >> 6) & 0x3F));
      bytes[k++] = (char)(0x80 | (c & 0x3F));
    }
  }
  return k;
}

// Find the exact output size and the prefix that fits without splitting a
// surrogate pair or a replacement character.
static size_t utf8_fitting_prefix(const uint16_t *units, size_t length,
                                  size_t capacity, size_t *written) {
  size_t read = 0, bytes = 0;
  while (read < length) {
    uint16_t unit = units[read];
    bool pair = unit >= 0xD800 && unit <= 0xDBFF && length - read > 1 &&
                units[read + 1] >= 0xDC00 && units[read + 1] <= 0xDFFF;
    unsigned width = pair ? 4 : unit < 0x80 ? 1 : unit < 0x800 ? 2 : 3;
    if (width > capacity - bytes)
      break;
    read += pair ? 2 : 1;
    bytes += width;
  }
  *written = bytes;
  return read;
}

size_t tsllvm_utf8_encoded_length(const uint16_t *units, size_t length) {
  size_t bytes;
  utf8_fitting_prefix(units, length, SIZE_MAX, &bytes);
  return bytes;
}

size_t tsllvm_utf8_encode_prefix(const uint16_t *units, size_t length,
                                 uint8_t *bytes, size_t capacity,
                                 size_t *written) {
  size_t read = utf8_fitting_prefix(units, length, capacity, written);
  *written = encode_units(units, read, (char *)bytes, true);
  return read;
}
