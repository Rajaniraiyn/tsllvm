// Included by tsllvm_rt.c after the Date runtime.
typedef int32_t (*intl_date_prepare_fn)(void);
typedef uint16_t *(*intl_date_format_fn)(double, int32_t *);

tsv tsllvm_rt_intl_date_prepare(intl_date_prepare_fn prepare) {
  return prepare() ? TSV_UNDEFINED : string_range_error("ICU error");
}

tsv tsllvm_rt_intl_date_en_us(intl_date_format_fn format, tsv value) {
  double time;
  if (value == TSV_UNDEFINED) {
    time = date_now_value();
  } else {
    tsv numeric = tsllvm_rt_unary_plus(value);
    if (numeric == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    time = to_d(numeric);
  }
  time = date_clip(time);
  if (isnan(time))
    return string_range_error("Invalid time value");

  int32_t length = 0;
  uint16_t *units = format(time, &length);
  if (!units)
    return string_range_error("ICU error");
  tsstr *result = str_alloc((uint32_t)length);
  memcpy(result->units, units, (size_t)length * sizeof(*units));
  free(units);
  return from_str(result);
}
