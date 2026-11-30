// Included by tsllvm_rt.c after the ordinary object runtime.
#include "tsllvm_icu_display_names.h"

typedef enum tsllvm_display_status (*intl_display_lookup_fn)(
    int32_t, const uint16_t *, uint32_t, uint16_t **, int32_t *);

static int32_t display_option(tsv object, const char *property,
                              const char *const *choices, size_t count,
                              int32_t default_value) {
  tsv value = get_property(object, ascii(property));
  if (value == TSV_EXCEPTION)
    return -1;
  if (value == TSV_UNDEFINED)
    return default_value;
  tsstr *text = to_string(value);
  if (!text)
    return -1;
  for (size_t i = 0; i < count; ++i)
    if (str_eq(text, ascii(choices[i])))
      return (int32_t)i;

  tsstr *message = str_concat(ascii("Value "), text);
  if (message)
    message = str_concat(
        message,
        ascii(" out of range for Intl.DisplayNames options property "));
  if (message)
    message = str_concat(message, ascii(property));
  if (message) {
    tsllvm_rt_error_constructor(RANGE_ERROR);
    tsllvm_rt_raise(make_error(RANGE_ERROR, from_str(message), TSV_UNDEFINED));
  }
  return -1;
}

tsv tsllvm_rt_intl_display_options(tsv options) {
  static const char *const matchers[] = {"lookup", "best fit"};
  static const char *const styles[] = {"long", "short", "narrow"};
  static const char *const types[] = {"language", "region",   "script",
                                      "currency", "calendar", "dateTimeField"};
  static const char *const fallbacks[] = {"code", "none"};
  static const char *const language_styles[] = {"dialect", "standard"};
  if (!is_object(options)) {
    type_error("invalid_argument");
    return TSV_EXCEPTION;
  }
  if (display_option(options, "localeMatcher", matchers, 2, 1) < 0)
    return TSV_EXCEPTION;
  int32_t style = display_option(options, "style", styles, 3, 0);
  if (style < 0)
    return TSV_EXCEPTION;
  int32_t type = display_option(options, "type", types, 6, 6);
  if (type < 0)
    return TSV_EXCEPTION;
  if (type == 6) {
    type_error("invalid_argument");
    return TSV_EXCEPTION;
  }
  int32_t fallback = display_option(options, "fallback", fallbacks, 2, 0);
  if (fallback < 0)
    return TSV_EXCEPTION;
  int32_t language =
      display_option(options, "languageDisplay", language_styles, 2, 0);
  if (language < 0)
    return TSV_EXCEPTION;

  int32_t result = (type + TSLLVM_DISPLAY_LANGUAGE) |
                   (style << TSLLVM_DISPLAY_STYLE_SHIFT) |
                   (fallback ? TSLLVM_DISPLAY_NO_FALLBACK : 0) |
                   (language ? TSLLVM_DISPLAY_STANDARD : 0);
  return from_d(result);
}

tsv tsllvm_rt_intl_display_name_en_us(intl_display_lookup_fn lookup_name,
                                      tsv options, tsv code) {
  tsstr *text = to_string(code);
  if (!text)
    return TSV_EXCEPTION;
  uint16_t *units;
  int32_t length;
  switch (lookup_name((int32_t)to_d(options), text->units, text->len, &units,
                      &length)) {
  case TSLLVM_DISPLAY_INVALID:
    return string_range_error("invalid_argument");
  case TSLLVM_DISPLAY_MISSING:
    return TSV_UNDEFINED;
  case TSLLVM_DISPLAY_ERROR:
    type_error("ICU error");
    return TSV_EXCEPTION;
  case TSLLVM_DISPLAY_OK:
    break;
  }
  tsstr *result = str_alloc((uint32_t)length);
  memcpy(result->units, units, (size_t)length * sizeof *units);
  free(units);
  return from_str(result);
}
