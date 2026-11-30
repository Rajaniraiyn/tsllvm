// Included by tsllvm_string_builtins.inc.

static tsv invalid_code_point(double number) {
  static const char prefix[] = "Invalid code point ";
  char message[sizeof prefix + 40];
  memcpy(message, prefix, sizeof prefix - 1);
  int length = num_format(number, message + sizeof prefix - 1);
  tsllvm_rt_throw_error("RangeError", 10, message, sizeof prefix - 1 + length);
  return TSV_EXCEPTION;
}

static tsv string_from_units(const tsv *args, uint64_t count,
                             bool code_points) {
  if (!count)
    return from_str(empty_string());

  unsigned max_width = code_points ? 2 : 1;
  uint64_t capacity =
      count > TSLLVM_MAX_STRING_LENGTH / max_width ? TSLLVM_MAX_STRING_LENGTH
                                                  : count * max_width;
  uint16_t local[32];
  uint16_t *units =
      capacity <= 32 ? local : xrealloc(NULL, capacity * sizeof *units);
  uint64_t length = 0;
  tsv result = TSV_EXCEPTION;
  for (uint64_t index = 0; index < count; index++) {
    double number;
    if (!numeric_argument(args[index], &number))
      goto finish;
    uint32_t point;
    if (code_points) {
      if (!(number >= 0 && number <= 0x10ffff && trunc(number) == number)) {
        result = invalid_code_point(number);
        goto finish;
      }
      point = (uint32_t)number;
    } else {
      point = (uint16_t)to_int32(number);
    }
    unsigned width = point > 0xffff ? 2 : 1;
    emit_utf16_point(length + width <= capacity ? units : NULL, &length, point);
  }

  if (length > TSLLVM_MAX_STRING_LENGTH) {
    result = range_error("Invalid string length");
  } else {
    tsstr *string = str_alloc((uint32_t)length);
    memcpy(string->units, units, length * sizeof *units);
    result = from_str(string);
  }

finish:
  if (units != local)
    free(units);
  return result;
}

static tsv string_from_char_code(tsv self, tsv receiver, const tsv *args,
                                 uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return string_from_units(args, count, false);
}

static tsv string_from_code_point(tsv self, tsv receiver, const tsv *args,
                                  uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return string_from_units(args, count, true);
}
