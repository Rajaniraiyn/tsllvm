// Included by tsllvm_rt.c.
#include "tsllvm_icu_segmenter.h"

typedef int32_t (*intl_segment_find_fn)(int32_t, const uint16_t *, int32_t,
                                        int32_t, int32_t *);

tsv tsllvm_rt_intl_segment_options(tsv options) {
  const char *service = "Intl.Segmenter";
  static const char *const choices[TSLLVM_SEGMENT_COUNT] = {
      [TSLLVM_SEGMENT_GRAPHEME] = "grapheme",
      [TSLLVM_SEGMENT_WORD] = "word",
      [TSLLVM_SEGMENT_SENTENCE] = "sentence",
  };
  if (options == TSV_UNDEFINED)
    return from_d(TSLLVM_SEGMENT_GRAPHEME);
  if (!is_object(options)) {
    type_error("invalid_argument");
    return TSV_EXCEPTION;
  }
  if (!intl_validate_locale_matcher(options, service))
    return TSV_EXCEPTION;
  int32_t granularity =
      intl_string_option(options, service, "granularity", choices,
                         TSLLVM_SEGMENT_COUNT, TSLLVM_SEGMENT_GRAPHEME);
  return granularity < 0 ? TSV_EXCEPTION : from_d(granularity);
}

tsv tsllvm_rt_intl_segment_text(tsv value) {
  tsstr *text = to_string(value);
  return text ? from_str(text) : TSV_EXCEPTION;
}

tsv tsllvm_rt_intl_segment_containing_en_us(intl_segment_find_fn find,
                                            tsv granularity, tsv input,
                                            tsv index) {
  tsv number = tsllvm_rt_unary_plus(index);
  if (number == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  double n = to_d(number);
  n = isnan(n) ? 0.0 : trunc(n);
  tsstr *text = as_str(input);
  if (n < 0 || n >= text->len)
    return TSV_UNDEFINED;
  int32_t mode = (int32_t)to_d(granularity);
  int32_t boundaries[2];
  int32_t kind = find(mode, text->units, text->len, (int32_t)n, boundaries);
  if (kind == TSLLVM_SEGMENT_ERROR)
    return range_error("ICU error");

  uint32_t length = boundaries[1] - boundaries[0];
  tsstr *segment = str_alloc(length);
  memcpy(segment->units, text->units + boundaries[0],
         (size_t)length * sizeof *segment->units);
  tsv result = tsllvm_rt_object_new();
  define(as_object(result), ascii("segment"), from_str(segment), DATA_PROPERTY);
  define(as_object(result), ascii("index"), from_d(boundaries[0]),
         DATA_PROPERTY);
  define(as_object(result), ascii("input"), input, DATA_PROPERTY);
  if (mode == TSLLVM_SEGMENT_WORD)
    define(as_object(result), ascii("isWordLike"),
           kind == TSLLVM_SEGMENT_WORD_LIKE ? TSV_TRUE : TSV_FALSE,
           DATA_PROPERTY);
  return result;
}
