// Included by tsllvm_typed_array_methods.c after the storage codecs.
static bool use_typed_array_byte_search(void) {
  static int enabled;
  if (!enabled)
    enabled = getenv("TSLLVM_DISABLE_TYPED_ARRAY_BYTE_SEARCH") ? -1 : 1;
  return enabled > 0;
}

static int64_t find_typed_array_element(tsview *view, int64_t start,
                                        int64_t stop, int64_t step, tsv sought,
                                        bool same_value_zero) {
  const uint8_t *bytes = typed_array_address(view, 0);
#define FIND_ELEMENTS(type, matches)                                           \
  do {                                                                         \
    for (int64_t i = start; i != stop; i += step) {                            \
      type element;                                                            \
      memcpy(&element, bytes + (uint64_t)i * sizeof element, sizeof element);  \
      if (matches)                                                             \
        return i;                                                              \
    }                                                                          \
    return -1;                                                                 \
  } while (0)

  if (binary_bigint_type(view->type)) {
    if (!is_bigint(sought))
      return -1;
    uint32_t scratch[2];
    bigview needle = bigint_view(sought, scratch);
    uint64_t magnitude = big_low_magnitude(needle);
    if (needle.count > 2 || (view->type == BIN_BIGUINT64 && needle.negative) ||
        (view->type == BIN_BIGINT64 &&
         magnitude > (uint64_t)INT64_MAX + needle.negative))
      return -1;
    uint64_t bits = needle.negative ? -magnitude : magnitude;
    FIND_ELEMENTS(uint64_t, element == bits);
  }

  if (!is_num(sought))
    return -1;
  double number = to_d(sought);
  if (view->type <= BIN_UINT8_CLAMPED && step > 0 && stop - start >= 32 &&
      !((tsbuffer *)as_object(view->buffer))->shared &&
      use_typed_array_byte_search()) {
    int min = view->type == BIN_INT8 ? INT8_MIN : 0;
    int max = view->type == BIN_INT8 ? INT8_MAX : UINT8_MAX;
    if (!(number >= min && number <= max) || trunc(number) != number)
      return -1;
    // The validated range is contiguous. libc can search it with the target's
    // vector implementation without boxing array elements.
    const uint8_t *match =
        memchr(bytes + start, (uint8_t)(int)number, (size_t)(stop - start));
    return match ? match - bytes : -1;
  }
  bool match_nan = same_value_zero && isnan(number);
  switch (view->type) {
  case BIN_INT8:
    FIND_ELEMENTS(int8_t, element == number);
  case BIN_UINT8:
  case BIN_UINT8_CLAMPED:
    FIND_ELEMENTS(uint8_t, element == number);
  case BIN_INT16:
    FIND_ELEMENTS(int16_t, element == number);
  case BIN_UINT16:
    FIND_ELEMENTS(uint16_t, element == number);
  case BIN_INT32:
    FIND_ELEMENTS(int32_t, element == number);
  case BIN_UINT32:
    FIND_ELEMENTS(uint32_t, element == number);
  case BIN_FLOAT16:
    FIND_ELEMENTS(uint16_t, read_half(element) == number ||
                                (match_nan && (element & 0x7fff) > 0x7c00));
  case BIN_FLOAT32:
    FIND_ELEMENTS(float, element == number || (match_nan && isnan(element)));
  case BIN_FLOAT64:
    FIND_ELEMENTS(double, element == number || (match_nan && isnan(element)));
  default:
    abort();
  }
#undef FIND_ELEMENTS
}
