// Included by tsllvm_rt.c.
#include "tsllvm_icu_segmenter.h"

typedef int32_t (*intl_segment_find_fn)(int32_t, const uint16_t *, int32_t,
                                        int32_t, int32_t *);
typedef int32_t (*intl_segment_find_locale_fn)(const char *, int32_t,
                                               const uint16_t *, int32_t,
                                               int32_t, int32_t *);
static const char segmenter_service[] = "Intl.Segmenter";
static const char *const segmenter_choices[TSLLVM_SEGMENT_COUNT] = {
    [TSLLVM_SEGMENT_GRAPHEME] = "grapheme",
    [TSLLVM_SEGMENT_WORD] = "word",
    [TSLLVM_SEGMENT_SENTENCE] = "sentence",
};

static bool segmenter_validate_matcher(tsv options) {
  if (options != TSV_UNDEFINED && !is_object(options)) {
    type_error("invalid_argument");
    return false;
  }
  return intl_validate_locale_matcher(options, segmenter_service);
}

static tsv segmenter_granularity(tsv options) {
  int32_t granularity = intl_string_option(
      options, segmenter_service, "granularity", segmenter_choices,
      TSLLVM_SEGMENT_COUNT, TSLLVM_SEGMENT_GRAPHEME);
  return granularity < 0 ? TSV_EXCEPTION : from_d(granularity);
}

tsv tsllvm_rt_intl_segment_options(tsv options) {
  return segmenter_validate_matcher(options) ? segmenter_granularity(options)
                                             : TSV_EXCEPTION;
}

tsv tsllvm_rt_intl_segment_configure(intl_canonicalizer canonicalize,
                                     intl_locale_resolver resolve, tsv locales,
                                     tsv options, tsv *granularity) {
  intl_locale_list list = {0};
  if (!gather_locales(canonicalize, locales, &list) ||
      !segmenter_validate_matcher(options)) {
    free_locale_list(&list);
    return TSV_EXCEPTION;
  }
  char *tag = resolve((const char *const *)list.tags, list.count);
  free_locale_list(&list);
  if (!tag)
    return range_error("ICU error");
  *granularity = segmenter_granularity(options);
  tsv locale = *granularity == TSV_EXCEPTION
                   ? TSV_EXCEPTION
                   : from_str(str_from_ascii(tag, strlen(tag)));
  free(tag);
  return locale;
}

static tsv segmenter_index(tsv index, uint32_t length) {
  tsv number = tsllvm_rt_unary_plus(index);
  if (number == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  double n = to_d(number);
  n = isnan(n) ? 0.0 : trunc(n);
  return n < 0 || n >= length ? TSV_UNDEFINED : from_d(n);
}

static tsv segmenter_record(tsv input, int32_t mode, int32_t kind,
                            const int32_t boundaries[2]) {
  if (kind == TSLLVM_SEGMENT_ERROR)
    return range_error("ICU error");

  tsstr *text = as_str(input);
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

tsv tsllvm_rt_intl_segment_containing_en_us(intl_segment_find_fn find,
                                            tsv granularity, tsv input,
                                            tsv index) {
  tsstr *text = as_str(input);
  tsv position = segmenter_index(index, text->len);
  if (position == TSV_EXCEPTION || position == TSV_UNDEFINED)
    return position;
  int32_t mode = (int32_t)to_d(granularity);
  int32_t boundaries[2];
  int32_t kind =
      find(mode, text->units, text->len, (int32_t)to_d(position), boundaries);
  return segmenter_record(input, mode, kind, boundaries);
}

tsv tsllvm_rt_intl_segment_containing(intl_segment_find_locale_fn find,
                                      tsv locale, tsv granularity, tsv input,
                                      tsv index) {
  tsstr *text = as_str(input);
  tsv position = segmenter_index(index, text->len);
  if (position == TSV_EXCEPTION || position == TSV_UNDEFINED)
    return position;
  char *tag = copy_intl_locale(locale);
  if (!tag || text->len > INT32_MAX) {
    free(tag);
    return range_error("ICU error");
  }
  int32_t mode = (int32_t)to_d(granularity);
  int32_t boundaries[2];
  int32_t kind = find(tag, mode, text->units, text->len,
                      (int32_t)to_d(position), boundaries);
  free(tag);
  return segmenter_record(input, mode, kind, boundaries);
}
