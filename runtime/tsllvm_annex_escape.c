// Included with the native String operations.

static unsigned legacy_escape_width(uint16_t unit) {
  if ((unit >= 'A' && unit <= 'Z') || (unit >= 'a' && unit <= 'z') ||
      (unit >= '0' && unit <= '9') ||
      (unit && unit < 128 && strchr("_@*+-./", unit)))
    return 1;
  return unit <= 0xff ? 3 : 6;
}

static tsv annex_escape(tsv self, tsv receiver, const tsv *args, uint64_t count,
                        NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsstr *input = to_string(tsllvm_rt_arg(args, count, 0));
  if (!input)
    return TSV_EXCEPTION;
  uint64_t length = 0;
  for (uint32_t i = 0; i < input->len; ++i)
    length += legacy_escape_width(input->units[i]);
  if (length == input->len)
    return from_str(input);
  if (length > TSLLVM_MAX_STRING_LENGTH)
    return range_error("Invalid string length");

  static const char hex[] = "0123456789ABCDEF";
  tsstr *output = str_alloc((uint32_t)length);
  uint16_t *dest = output->units;
  for (uint32_t i = 0; i < input->len; ++i) {
    uint16_t unit = input->units[i];
    unsigned width = legacy_escape_width(unit);
    if (width == 1) {
      *dest++ = unit;
      continue;
    }
    *dest++ = '%';
    if (width == 6) {
      *dest++ = 'u';
      *dest++ = hex[unit >> 12];
      *dest++ = hex[(unit >> 8) & 0xf];
    }
    *dest++ = hex[(unit >> 4) & 0xf];
    *dest++ = hex[unit & 0xf];
  }
  return from_str(output);
}

static uint16_t legacy_unescape_unit(const tsstr *input, uint32_t *index) {
  uint32_t start = (*index)++;
  uint16_t unit = input->units[start];
  if (unit != '%' || input->len - start < 3)
    return unit;
  bool unicode = input->len - start >= 6 && input->units[start + 1] == 'u';
  uint32_t begin = start + (unicode ? 2 : 1);
  uint32_t end = begin + (unicode ? 4 : 2);
  uint16_t decoded = 0;
  for (uint32_t i = begin; i < end; ++i) {
    int digit = ascii_hex_value(input->units[i]);
    if (digit < 0)
      return unit;
    decoded = (decoded << 4) | digit;
  }
  *index = end;
  return decoded;
}

static tsv annex_unescape(tsv self, tsv receiver, const tsv *args,
                          uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsstr *input = to_string(tsllvm_rt_arg(args, count, 0));
  if (!input)
    return TSV_EXCEPTION;
  uint32_t first = 0;
  while (first < input->len && input->units[first] != '%')
    ++first;
  if (first == input->len)
    return from_str(input);

  tsstr *output = str_alloc(input->len);
  memcpy(output->units, input->units, first * sizeof(uint16_t));
  uint32_t written = first;
  for (uint32_t i = first; i < input->len;)
    output->units[written++] = legacy_unescape_unit(input, &i);
  output->len = written;
  return from_str(output);
}
