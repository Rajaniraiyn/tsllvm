// Quote literal text for embedding in a regular expression pattern.

static unsigned regexp_escape_sequence(uint32_t point, bool first,
                                       uint16_t out[6]) {
  static const char control[32] = {
      ['\f'] = 'f', ['\n'] = 'n', ['\r'] = 'r', ['\t'] = 't', ['\v'] = 'v'};
  out[0] = '\\';
  if (point < sizeof control && control[point]) {
    out[1] = control[point];
    return 2;
  }
  if (point && point < 128 && strchr("^$\\.*+?()[]{}|/", point)) {
    out[1] = (uint16_t)point;
    return 2;
  }
  bool leading_alnum = first && ((point >= '0' && point <= '9') ||
                                 (point >= 'A' && point <= 'Z') ||
                                 (point >= 'a' && point <= 'z'));
  bool punctuator = point && point < 128 && strchr(",-=<>#&!%:;@~'`\"", point);
  if (!leading_alnum && !punctuator && !is_js_ws(point) &&
      !is_utf16_surrogate(point))
    return 0;

  static const char hex[] = "0123456789abcdef";
  unsigned digits = point <= 0xff ? 2 : 4;
  out[1] = digits == 2 ? 'x' : 'u';
  for (unsigned i = 0; i < digits; ++i)
    out[2 + i] = hex[(point >> (4 * (digits - i - 1))) & 0xf];
  return digits + 2;
}

static uint64_t regexp_escape_units(tsstr *input, uint16_t *output) {
  uint64_t length = 0;
  for (uint32_t position = 0; position < input->len;) {
    uint32_t start = position;
    uint32_t point = string_code_point(input, &position);
    uint16_t sequence[6];
    unsigned count = regexp_escape_sequence(point, start == 0, sequence);
    if (count) {
      if (output)
        memcpy(output + length, sequence, count * sizeof(uint16_t));
      length += count;
    } else {
      size_t units = position - start;
      if (output)
        memcpy(output + length, input->units + start, units * sizeof(uint16_t));
      length += units;
    }
  }
  return length;
}

static tsv regexp_escape(tsv self, tsv receiver, const tsv *args,
                         uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = tsllvm_rt_arg(args, count, 0);
  if (!is_str(value))
    return type_error("input argument must be a string");
  tsstr *input = as_str(value);
  uint64_t length = regexp_escape_units(input, NULL);
  if (length == input->len)
    return value;
  if (length > TSLLVM_MAX_STRING_LENGTH)
    return range_error("Invalid string length");
  tsstr *output = str_alloc((uint32_t)length);
  regexp_escape_units(input, output->units);
  return from_str(output);
}
