// Included by tsllvm_rt.c after the ordinary object runtime.
#include "../icu/tsllvm_icu_display_names.h"

typedef enum tsllvm_display_status (*intl_display_lookup_fn)(
    int32_t, const uint16_t *, uint32_t, uint16_t **, int32_t *);
typedef enum tsllvm_display_status (*intl_display_lookup_locale_fn)(
    const char *, int32_t, const uint16_t *, uint32_t, uint16_t **, int32_t *);

static const char display_service[] = "Intl.DisplayNames";
static const char *const display_styles[] = {"long", "short", "narrow"};
static const char *const display_types[] = {
    "language", "region", "script", "currency", "calendar", "dateTimeField"};
static const char *const display_fallbacks[] = {"code", "none"};
static const char *const display_language_styles[] = {"dialect", "standard"};

static bool display_validate_matcher(tsv options) {
  if (!is_object(options)) {
    type_error("invalid_argument");
    return false;
  }
  return intl_validate_locale_matcher(options, display_service);
}

static tsv display_options(tsv options) {
  int32_t style = intl_string_option(options, display_service, "style",
                                     display_styles, 3, 0);
  if (style < 0)
    return TSV_EXCEPTION;
  int32_t type =
      intl_string_option(options, display_service, "type", display_types, 6, 6);
  if (type < 0)
    return TSV_EXCEPTION;
  if (type == 6) {
    type_error("invalid_argument");
    return TSV_EXCEPTION;
  }
  int32_t fallback = intl_string_option(options, display_service, "fallback",
                                        display_fallbacks, 2, 0);
  if (fallback < 0)
    return TSV_EXCEPTION;
  int32_t language =
      intl_string_option(options, display_service, "languageDisplay",
                         display_language_styles, 2, 0);
  if (language < 0)
    return TSV_EXCEPTION;

  int32_t result = (type + TSLLVM_DISPLAY_LANGUAGE) |
                   (style << TSLLVM_DISPLAY_STYLE_SHIFT) |
                   (fallback ? TSLLVM_DISPLAY_NO_FALLBACK : 0) |
                   (language ? TSLLVM_DISPLAY_STANDARD : 0);
  return from_d(result);
}

tsv tsllvm_rt_intl_display_options(tsv options) {
  return display_validate_matcher(options) ? display_options(options)
                                           : TSV_EXCEPTION;
}

tsv tsllvm_rt_intl_display_configure(intl_canonicalizer canonicalize,
                                     intl_locale_resolver resolve, tsv locales,
                                     tsv options, tsv *resolved_options) {
  intl_locale_list list = {0};
  if (!gather_locales(canonicalize, locales, &list) ||
      !display_validate_matcher(options)) {
    free_locale_list(&list);
    return TSV_EXCEPTION;
  }
  char *tag = resolve((const char *const *)list.tags, list.count);
  free_locale_list(&list);
  if (!tag)
    return range_error("ICU error");
  *resolved_options = display_options(options);
  tsv locale = *resolved_options == TSV_EXCEPTION
                   ? TSV_EXCEPTION
                   : from_str(str_from_ascii(tag, strlen(tag)));
  free(tag);
  return locale;
}

static tsv display_text(enum tsllvm_display_status status, uint16_t *units,
                        int32_t length) {
  switch (status) {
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

tsv tsllvm_rt_intl_display_name_en_us(intl_display_lookup_fn lookup_name,
                                      tsv options, tsv code) {
  tsstr *text = to_string(code);
  if (!text)
    return TSV_EXCEPTION;
  uint16_t *units = NULL;
  int32_t length = 0;
  enum tsllvm_display_status status = lookup_name(
      (int32_t)to_d(options), text->units, text->len, &units, &length);
  return display_text(status, units, length);
}

tsv tsllvm_rt_intl_display_name(intl_display_lookup_locale_fn lookup_name,
                                tsv locale, tsv options, tsv code) {
  tsstr *text = to_string(code);
  if (!text)
    return TSV_EXCEPTION;
  char *tag = copy_intl_locale(locale);
  if (!tag)
    return type_error("ICU error");
  uint16_t *units = NULL;
  int32_t length = 0;
  enum tsllvm_display_status status = lookup_name(
      tag, (int32_t)to_d(options), text->units, text->len, &units, &length);
  free(tag);
  return display_text(status, units, length);
}
