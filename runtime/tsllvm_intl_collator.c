// Included by tsllvm_rt.c. The function pointer selects the linked provider.
typedef int32_t (*intl_compare_fn)(int32_t, const char *, const uint16_t *,
                                   int32_t, const uint16_t *, int32_t);
typedef int32_t (*intl_compare_at_locale_fn)(const char *, const uint16_t *,
                                             int32_t, const uint16_t *,
                                             int32_t);

static tsv collator_result(int32_t result) {
  if (result == INT32_MIN) {
    tsllvm_rt_throw_error("Error", 5, "ICU error", 9);
    return TSV_EXCEPTION;
  }
  return from_d(result);
}

tsv tsllvm_rt_intl_collator_en_us(intl_compare_fn compare, int32_t options,
                                  const char *collation, tsv left, tsv right) {
  tsstr *left_string = to_string(left);
  if (!left_string)
    return TSV_EXCEPTION;
  tsstr *right_string = to_string(right);
  if (!right_string)
    return TSV_EXCEPTION;

  int32_t result =
      compare(options, collation, left_string->units, left_string->len,
              right_string->units, right_string->len);
  return collator_result(result);
}

tsv tsllvm_rt_intl_collator_at_locale(intl_compare_at_locale_fn compare,
                                      tsv locale, tsv left, tsv right) {
  tsstr *left_string = to_string(left);
  if (!left_string)
    return TSV_EXCEPTION;
  tsstr *right_string = to_string(right);
  if (!right_string)
    return TSV_EXCEPTION;

  tsstr *tag = as_str(locale);
  char *ascii_tag = malloc((size_t)tag->len + 1);
  if (!ascii_tag)
    return collator_result(INT32_MIN);
  for (uint32_t i = 0; i < tag->len; ++i)
    ascii_tag[i] = (char)tag->units[i];
  ascii_tag[tag->len] = 0;
  int32_t result = compare(ascii_tag, left_string->units, left_string->len,
                           right_string->units, right_string->len);
  free(ascii_tag);
  return collator_result(result);
}
