// Decode UTF-8 with replacement of each maximal malformed prefix.
static tsstr *decode_utf8(const uint8_t *bytes, size_t length) {
  tsstr *result = str_alloc((uint32_t)length);
  uint32_t written = 0;
  for (size_t i = 0; i < length;) {
    uint8_t lead = bytes[i++];
    if (lead < 0x80) {
      result->units[written++] = lead;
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
      result->units[written++] = 0xFFFD;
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
      result->units[written++] = 0xFFFD;
    } else if (codepoint < 0x10000) {
      result->units[written++] = (uint16_t)codepoint;
    } else {
      codepoint -= 0x10000;
      result->units[written++] = (uint16_t)(0xD800 + (codepoint >> 10));
      result->units[written++] = (uint16_t)(0xDC00 + (codepoint & 0x3FF));
    }
  }
  result->len = written;
  return result;
}
