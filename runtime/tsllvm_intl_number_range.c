// Included after the shared NumberFormat number and parts conversion.
#include "tsllvm_icu_number_range.h"

static int32_t copy_number_range(void *out, const char *type,
                                 const uint16_t *units, int32_t length,
                                 const char *source) {
  (void)type;
  (void)source;
  if ((uint32_t)length > TSLLVM_MAX_STRING_LENGTH) {
    range_error("Invalid string length");
    return 0;
  }
  tsstr *text = str_alloc((uint32_t)length);
  memcpy(text->units, units, (size_t)length * sizeof *units);
  *(tsv *)out = from_str(text);
  return 1;
}

static tsv intl_number_range_error(const char *endpoint, tsv value,
                                   int error_kind) {
  tsstr *description = intl_value_description(value);
  tsstr *message = str_concat(ascii("Invalid "), ascii(endpoint));
  if (message)
    message = str_concat(message, ascii(" : "));
  if (message && description)
    message = str_concat(message, description);
  return message ? throw_boxed_error(error_kind, from_str(message))
                 : TSV_EXCEPTION;
}

tsv tsllvm_rt_intl_number_range(tsllvm_icu_number_range_fn format, tsv locale,
                                tsv public_locale, tsv skeleton, tsv start,
                                tsv end, int32_t parts) {
  if (start == TSV_UNDEFINED)
    return intl_number_range_error("start", start, TYPE_ERROR);
  if (end == TSV_UNDEFINED)
    return intl_number_range_error("end", end, TYPE_ERROR);
  intl_number_input a, b;
  if (!prepare_intl_number(start, &a))
    return TSV_EXCEPTION;
  if (!prepare_intl_number(end, &b)) {
    free(a.decimal);
    return TSV_EXCEPTION;
  }
  tsv result = TSV_EXCEPTION;
  if (!a.decimal && isnan(a.number)) {
    intl_number_range_error("start", start, RANGE_ERROR);
  } else if (!b.decimal && isnan(b.number)) {
    intl_number_range_error("end", end, RANGE_ERROR);
  } else {
    char *effective = copy_intl_locale(locale);
    char *visible = copy_intl_locale(public_locale);
    char *options = copy_intl_locale(skeleton);
    if (effective && visible && options) {
      tsv out = parts ? tsllvm_rt_array_new() : TSV_UNDEFINED;
      tsllvm_icu_range_endpoint x = {a.number, a.decimal, a.decimal_length};
      tsllvm_icu_range_endpoint y = {b.number, b.decimal, b.decimal_length};
      if (format(effective, visible, options, &x, &y, parts,
                 parts ? intl_append_utf16_part : copy_number_range, &out))
        result = out;
    }
    free(effective);
    free(visible);
    free(options);
    if (result == TSV_EXCEPTION && pending_exception == TSV_HOLE)
      type_error("ICU error");
  }
  free(a.decimal);
  free(b.decimal);
  return result;
}
