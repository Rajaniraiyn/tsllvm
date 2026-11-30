// Included by tsllvm_rt.c after the ordinary object runtime.
#include "tsllvm_icu_display_names.h"

typedef enum tsllvm_display_status (*intl_display_lookup_fn)(
    int32_t, const uint16_t *, uint32_t, uint16_t **, int32_t *);

tsv tsllvm_rt_intl_display_options(tsv options) {
  const char *service = "Intl.DisplayNames";
  static const char *const styles[] = {"long", "short", "narrow"};
  static const char *const types[] = {"language", "region",   "script",
                                      "currency", "calendar", "dateTimeField"};
  static const char *const fallbacks[] = {"code", "none"};
  static const char *const language_styles[] = {"dialect", "standard"};
  if (!is_object(options)) {
    type_error("invalid_argument");
    return TSV_EXCEPTION;
  }
  if (!intl_validate_locale_matcher(options, service))
    return TSV_EXCEPTION;
  int32_t style = intl_string_option(options, service, "style", styles, 3, 0);
  if (style < 0)
    return TSV_EXCEPTION;
  int32_t type = intl_string_option(options, service, "type", types, 6, 6);
  if (type < 0)
    return TSV_EXCEPTION;
  if (type == 6) {
    type_error("invalid_argument");
    return TSV_EXCEPTION;
  }
  int32_t fallback =
      intl_string_option(options, service, "fallback", fallbacks, 2, 0);
  if (fallback < 0)
    return TSV_EXCEPTION;
  int32_t language = intl_string_option(options, service, "languageDisplay",
                                        language_styles, 2, 0);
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
    return range_error("invalid_argument");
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
