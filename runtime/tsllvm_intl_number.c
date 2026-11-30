// Included after the shared number, BigInt and string operations.
typedef uint16_t *(*intl_default_number_format)(double, const char *, int32_t,
                                                int32_t *);
typedef uint16_t *(*intl_number_skeleton_format)(const char *, double,
                                                 const char *, int32_t,
                                                 int32_t *);

static bool intl_decimal_input(tsstr *text, double *number, tsstr **decimal) {
  const uint16_t *begin = text->units, *end = text->units + text->len;
  while (begin < end && is_js_ws(*begin))
    ++begin;
  while (end > begin && is_js_ws(end[-1]))
    --end;
  if (end - begin > 2 && begin[0] == '0') {
    uint16_t prefix = begin[1] | 0x20;
    if (prefix == 'x' || prefix == 'o' || prefix == 'b') {
      tsv integer = bigint_parse(begin, end);
      if (integer == TSV_EXCEPTION)
        return false;
      if (is_bigint(integer)) {
        *decimal = bigint_string(integer, 10);
        return *decimal != NULL;
      }
      *number = NAN;
      return true;
    }
  }
  *number = str_to_num(text);
  if (isfinite(*number) && *number != 0.0) {
    uint32_t length = (uint32_t)(end - begin);
    *decimal = str_alloc(length);
    memcpy((*decimal)->units, begin, (size_t)length * sizeof(*begin));
  }
  return true;
}

static tsv format_intl_number(intl_default_number_format standard,
                              intl_number_skeleton_format custom,
                              const char *skeleton, tsv input) {
  tsv value = number_primitive(input);
  if (value == TSV_EXCEPTION)
    return TSV_EXCEPTION;

  double number = NAN;
  tsstr *decimal = NULL;
  if (is_bigint(value)) {
    decimal = bigint_string(value, 10);
    if (!decimal)
      return TSV_EXCEPTION;
  } else if (is_str(value)) {
    if (!intl_decimal_input(as_str(value), &number, &decimal))
      return TSV_EXCEPTION;
  } else {
    value = tsllvm_rt_unary_plus(value);
    if (value == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    number = to_d(value);
  }

  char *ascii_decimal = NULL;
  if (decimal) {
    ascii_decimal = malloc((size_t)decimal->len + 1);
    if (!ascii_decimal)
      return range_error("ICU error");
    for (uint32_t i = 0; i < decimal->len; ++i)
      ascii_decimal[i] = (char)decimal->units[i];
    ascii_decimal[decimal->len] = 0;
  }
  int32_t length = 0;
  int32_t size = decimal ? (int32_t)decimal->len : 0;
  uint16_t *units = skeleton
                        ? custom(skeleton, number, ascii_decimal, size, &length)
                        : standard(number, ascii_decimal, size, &length);
  free(ascii_decimal);
  if (!units)
    return range_error("ICU error");
  if (length < 0 || (uint32_t)length > TSLLVM_MAX_STRING_LENGTH) {
    free(units);
    return range_error("Invalid string length");
  }
  tsstr *result = str_alloc((uint32_t)length);
  memcpy(result->units, units, (size_t)length * sizeof(*units));
  free(units);
  return from_str(result);
}

tsv tsllvm_rt_intl_number_en_us(intl_default_number_format format, tsv input) {
  return format_intl_number(format, NULL, NULL, input);
}

tsv tsllvm_rt_intl_number_with_skeleton_en_us(
    intl_number_skeleton_format format, const char *skeleton, tsv input) {
  return format_intl_number(NULL, format, skeleton, input);
}

tsv tsllvm_rt_intl_number_at_locale(intl_number_skeleton_format format,
                                    tsv locale, tsv input) {
  tsstr *tag = as_str(locale);
  char *ascii_tag = malloc((size_t)tag->len + 1);
  if (!ascii_tag)
    return range_error("ICU error");
  for (uint32_t i = 0; i < tag->len; ++i)
    ascii_tag[i] = (char)tag->units[i];
  ascii_tag[tag->len] = 0;
  tsv result = format_intl_number(NULL, format, ascii_tag, input);
  free(ascii_tag);
  return result;
}
