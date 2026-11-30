// Included by tsllvm_rt.c after the Date runtime.
typedef int32_t (*intl_date_prepare_fn)(void);
typedef uint16_t *(*intl_date_format_fn)(double, int32_t *);
typedef uint16_t *(*intl_date_method_fn)(double, int32_t, int32_t *);
typedef uint16_t *(*intl_date_skeleton_fn)(const char *, int32_t, double,
                                           int32_t *);
typedef uint16_t *(*intl_date_styles_fn)(int32_t, int32_t, double, int32_t *);

static tsv intl_date_string(uint16_t *units, int32_t length) {
  if (!units)
    return range_error("ICU error");
  tsstr *result = str_alloc((uint32_t)length);
  memcpy(result->units, units, (size_t)length * sizeof(*units));
  free(units);
  return from_str(result);
}

tsv tsllvm_rt_intl_date_prepare(intl_date_prepare_fn prepare) {
  return prepare() ? TSV_UNDEFINED : range_error("ICU error");
}

static tsv intl_date_format_time(tsv value) {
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
  return isnan(time) ? range_error("Invalid time value") : from_d(time);
}

tsv tsllvm_rt_intl_date_en_us(intl_date_format_fn format, tsv value) {
  tsv time = intl_date_format_time(value);
  if (time == TSV_EXCEPTION)
    return time;
  int32_t length = 0;
  uint16_t *units = format(to_d(time), &length);
  return intl_date_string(units, length);
}

tsv tsllvm_rt_intl_date_with_skeleton_en_us(intl_date_skeleton_fn format,
                                            const char *fields, int32_t utc,
                                            tsv value) {
  tsv time = intl_date_format_time(value);
  if (time == TSV_EXCEPTION)
    return time;
  int32_t length = 0;
  uint16_t *units = format(fields, utc, to_d(time), &length);
  return intl_date_string(units, length);
}

tsv tsllvm_rt_intl_date_with_styles_en_us(intl_date_styles_fn format,
                                          int32_t styles, int32_t utc,
                                          tsv value) {
  tsv time = intl_date_format_time(value);
  if (time == TSV_EXCEPTION)
    return time;
  int32_t length = 0;
  uint16_t *units = format(styles, utc, to_d(time), &length);
  return intl_date_string(units, length);
}

tsv tsllvm_rt_intl_date_method_en_us(intl_date_method_fn format, tsv receiver,
                                     int32_t mode) {
  tsdate *date = date_require(receiver, NULL);
  if (!date)
    return TSV_EXCEPTION;
  if (isnan(date->value))
    return from_str(date_invalid());

  int32_t length = 0;
  uint16_t *units = format(date->value, mode, &length);
  return intl_date_string(units, length);
}
