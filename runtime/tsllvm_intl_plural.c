// Included by tsllvm_rt.c.
typedef int32_t (*intl_plural_select_fn)(const char *, int32_t, double,
                                         uint16_t *);

static tsv intl_plural_category(const uint16_t *category, int32_t length) {
  if (length < 0 || length > 8)
    return range_error("ICU error");
  tsstr *result = str_alloc((uint32_t)length);
  memcpy(result->units, category, (size_t)length * sizeof *category);
  return from_str(result);
}

tsv tsllvm_rt_intl_plural_en_us(intl_plural_select_fn select,
                                const char *digits, int32_t ordinal,
                                tsv value) {
  tsv numeric = tsllvm_rt_unary_plus(value);
  if (numeric == TSV_EXCEPTION)
    return TSV_EXCEPTION;

  uint16_t category[8];
  int32_t length = select(digits, ordinal, to_d(numeric), category);
  return intl_plural_category(category, length);
}
