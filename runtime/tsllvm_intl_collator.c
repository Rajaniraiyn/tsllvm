// Included by tsllvm_rt.c. The function pointer selects the linked provider.
typedef int32_t (*intl_compare_fn)(int32_t, const char *, const uint16_t *,
                                   int32_t, const uint16_t *, int32_t);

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
  if (result == INT32_MIN) {
    tsllvm_rt_throw_error("Error", 5, "ICU error", 9);
    return TSV_EXCEPTION;
  }
  return from_d(result);
}
