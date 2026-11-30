// Included after the shared exact mathematical-value conversion.
#include "tsllvm_icu_number_parts.h"

typedef int32_t (*intl_number_parts_fn)(const char *, double, const char *,
                                        int32_t,
                                        tsllvm_icu_number_part_callback,
                                        void *);
typedef int32_t (*intl_number_locale_parts_fn)(const char *, const char *,
                                               double, const char *, int32_t,
                                               tsllvm_icu_number_part_callback,
                                               void *);

static int32_t append_number_part(void *result, const char *type,
                                  const uint16_t *units, int32_t length,
                                  const char *source) {
  if ((uint32_t)length > TSLLVM_MAX_STRING_LENGTH) {
    range_error("Invalid string length");
    return 0;
  }
  tsstr *text = str_alloc((uint32_t)length);
  memcpy(text->units, units, (size_t)length * sizeof *units);
  return intl_append_part_with(*(tsv *)result, type, from_str(text), "source",
                               source ? from_str(ascii(source))
                                      : TSV_UNDEFINED);
}

static tsv materialize_number_parts(intl_number_parts_fn fixed,
                                    intl_number_locale_parts_fn format,
                                    tsv locale, const char *skeleton,
                                    tsv input) {
  intl_number_input number;
  if (!prepare_intl_number(input, &number))
    return TSV_EXCEPTION;
  char *tag = format ? copy_intl_locale(locale) : NULL;
  if (format && !tag) {
    free(number.decimal);
    return range_error("ICU error");
  }
  tsv array = tsllvm_rt_array_new();
  int32_t ok = fixed
                   ? fixed(skeleton, number.number, number.decimal,
                           number.decimal_length, append_number_part, &array)
                   : format(tag, skeleton, number.number, number.decimal,
                            number.decimal_length, append_number_part, &array);
  free(number.decimal);
  free(tag);
  if (ok)
    return array;
  if (pending_exception == TSV_HOLE)
    type_error("ICU error");
  return TSV_EXCEPTION;
}

tsv tsllvm_rt_intl_number_parts_en_us(intl_number_parts_fn format,
                                      const char *skeleton, tsv input) {
  return materialize_number_parts(format, NULL, TSV_UNDEFINED, skeleton, input);
}

tsv tsllvm_rt_intl_number_parts_at_locale(intl_number_locale_parts_fn format,
                                          tsv locale, const char *skeleton,
                                          tsv input) {
  return materialize_number_parts(NULL, format, locale, skeleton, input);
}
