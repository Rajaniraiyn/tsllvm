// The target-independent encoder uses the runtime's existing UTF-8 writer.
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

static size_t tsllvm_simdutf_encoded_length(const uint16_t *units,
                                            size_t length) {
  size_t bytes;
  utf8_fitting_prefix(units, length, SIZE_MAX, &bytes);
  return bytes;
}

static size_t tsllvm_simdutf_encode(const uint16_t *units, size_t length,
                                    uint8_t *bytes, size_t capacity,
                                    size_t *written) {
  size_t read = utf8_fitting_prefix(units, length, capacity, written);
  *written = encode_units(units, read, (char *)bytes, true);
  return read;
}
