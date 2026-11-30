// Included by tsllvm_rt.c.
typedef int32_t (*intl_segment_find_fn)(const uint16_t *, int32_t, int32_t,
                                        int32_t *);

tsv tsllvm_rt_intl_segment_text(tsv value) {
  tsstr *text = to_string(value);
  return text ? from_str(text) : TSV_EXCEPTION;
}

tsv tsllvm_rt_intl_segment_containing_en_us(intl_segment_find_fn find,
                                            tsv input, tsv index) {
  tsv number = tsllvm_rt_unary_plus(index);
  if (number == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  double n = to_d(number);
  n = isnan(n) ? 0.0 : trunc(n);
  tsstr *text = as_str(input);
  if (n < 0 || n >= text->len)
    return TSV_UNDEFINED;
  int32_t boundaries[2];
  if (!find(text->units, text->len, (int32_t)n, boundaries))
    return string_range_error("ICU error");

  uint32_t length = boundaries[1] - boundaries[0];
  tsstr *segment = str_alloc(length);
  memcpy(segment->units, text->units + boundaries[0],
         (size_t)length * sizeof *segment->units);
  tsv result = tsllvm_rt_object_new();
  define(as_object(result), ascii("segment"), from_str(segment), DATA_PROPERTY);
  define(as_object(result), ascii("index"), from_d(boundaries[0]),
         DATA_PROPERTY);
  define(as_object(result), ascii("input"), input, DATA_PROPERTY);
  return result;
}
