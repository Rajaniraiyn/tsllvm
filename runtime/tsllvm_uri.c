// Included with the native String operations.

static bool uri_reserved(uint32_t point) {
  return point && point < 128 && strchr(";/?:@&=+$,#", (int)point);
}

static bool uri_unescaped(uint32_t point) {
  return (point >= 'A' && point <= 'Z') || (point >= 'a' && point <= 'z') ||
         (point >= '0' && point <= '9') ||
         (point && point < 128 && strchr("-_.!~*'()", (int)point));
}

static tsv malformed_uri(void) {
  tsllvm_rt_throw_error("URIError", 8, "URI malformed", 13);
  return TSV_EXCEPTION;
}

static uint64_t uri_encode_units(tsstr *input, bool preserve, uint16_t *out) {
  static const char hex[] = "0123456789ABCDEF";
  uint64_t written = 0;
  for (uint32_t i = 0; i < input->len;) {
    uint32_t point = string_code_point(input, &i);
    if (point >= 0xd800 && point <= 0xdfff)
      return UINT64_MAX;
    if (uri_unescaped(point) || (preserve && uri_reserved(point))) {
      if (out)
        out[written] = (uint16_t)point;
      ++written;
      continue;
    }

    unsigned width = point < 0x80      ? 1
                     : point < 0x800   ? 2
                     : point < 0x10000 ? 3
                                       : 4;
    if (out) {
      static const uint8_t prefixes[] = {0, 0, 0xc0, 0xe0, 0xf0};
      for (unsigned octet = 0; octet < width; ++octet) {
        unsigned shift = (width - octet - 1) * 6;
        uint8_t byte = octet ? 0x80 | ((point >> shift) & 0x3f)
                             : prefixes[width] | (point >> shift);
        uint16_t *escape = out + written + octet * 3;
        escape[0] = '%';
        escape[1] = hex[byte >> 4];
        escape[2] = hex[byte & 0xf];
      }
    }
    written += width * 3;
  }
  return written;
}

static tsv uri_encode(tsstr *input, bool preserve) {
  uint64_t length = uri_encode_units(input, preserve, NULL);
  if (length == UINT64_MAX)
    return malformed_uri();
  if (length > MAX_STRING_LENGTH)
    return string_range_error("Invalid string length");
  if (length == input->len)
    return from_str(input);
  tsstr *out = str_alloc((uint32_t)length);
  uri_encode_units(input, preserve, out->units);
  return from_str(out);
}

static int uri_hex_value(uint16_t digit) {
  if (digit >= '0' && digit <= '9')
    return digit - '0';
  uint16_t lower = digit | 0x20;
  return lower >= 'a' && lower <= 'f' ? lower - 'a' + 10 : -1;
}

static int uri_read_octet(const tsstr *input, uint32_t *position) {
  uint32_t i = *position;
  if (input->len - i < 3 || input->units[i] != '%')
    return -1;
  int high = uri_hex_value(input->units[i + 1]);
  int low = uri_hex_value(input->units[i + 2]);
  if (high < 0 || low < 0)
    return -1;
  *position = i + 3;
  return (high << 4) | low;
}

static bool uri_read_point(const tsstr *input, uint32_t *position,
                           uint32_t *point) {
  int lead = uri_read_octet(input, position);
  if (lead < 0 || lead >= 0xf5)
    return false;
  if (lead < 0x80) {
    *point = (uint32_t)lead;
    return true;
  }
  if (lead < 0xc2)
    return false;

  unsigned remaining = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
  static const uint32_t minimum[] = {0, 0x80, 0x800, 0x10000};
  uint32_t value = lead & (0x3f >> remaining);
  for (unsigned i = 0; i < remaining; ++i) {
    int byte = uri_read_octet(input, position);
    if (byte < 0x80 || byte >= 0xc0)
      return false;
    value = (value << 6) | (byte & 0x3f);
  }
  if (value < minimum[remaining] || value > 0x10ffff ||
      (value >= 0xd800 && value <= 0xdfff))
    return false;
  *point = value;
  return true;
}

static tsv uri_decode(tsstr *input, bool preserve) {
  uint32_t first_escape = 0;
  while (first_escape < input->len && input->units[first_escape] != '%')
    ++first_escape;
  if (first_escape == input->len)
    return from_str(input);
  tsstr *out = str_alloc(input->len);
  uint64_t written = first_escape;
  memcpy(out->units, input->units, first_escape * sizeof(uint16_t));
  for (uint32_t i = first_escape; i < input->len;) {
    if (input->units[i] != '%') {
      out->units[written++] = input->units[i++];
      continue;
    }
    uint32_t start = i;
    uint32_t point;
    if (!uri_read_point(input, &i, &point))
      return malformed_uri();
    if (preserve && uri_reserved(point)) {
      memcpy(out->units + written, input->units + start, 3 * sizeof(uint16_t));
      written += 3;
    } else {
      emit_utf16_point(out->units, &written, point);
    }
  }
  out->len = (uint32_t)written;
  return from_str(out);
}

#define URI_FUNCTION(name, transform, preserve)                                \
  static tsv name(tsv self, tsv receiver, const tsv *args, uint64_t count,     \
                  NATIVE_NEW_TARGET) {                                         \
    (void)self;                                                                \
    (void)receiver;                                                            \
    tsstr *input = to_string(tsllvm_rt_arg(args, count, 0));                   \
    return input ? transform(input, preserve) : TSV_EXCEPTION;                 \
  }
URI_FUNCTION(uri_encode_full, uri_encode, true)
URI_FUNCTION(uri_encode_component, uri_encode, false)
URI_FUNCTION(uri_decode_full, uri_decode, true)
URI_FUNCTION(uri_decode_component, uri_decode, false)
#undef URI_FUNCTION
