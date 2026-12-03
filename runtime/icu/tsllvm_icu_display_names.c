#include "tsllvm_icu_display_names.h"
#include "tsllvm_icu_buffer.h"
#include "tsllvm_icu_locale.h"
#include "tsllvm_icu_locale_profile.h"
#include "tsllvm_icu_provider.h"

#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/udatpg.h>
#include <unicode/uldnames.h>

extern const unsigned char tsllvm_icu_display_locale_profile[];
static tsllvm_icu_locale_profile profile;
static pthread_once_t profile_once = PTHREAD_ONCE_INIT;

static void load_profile(void) {
  tsllvm_icu_load_locale_profile(&profile, tsllvm_icu_display_locale_profile);
}

char *tsllvm_icu_resolve_display_locale(const char *const *requests,
                                        size_t request_count) {
  if (!tsllvm_icu_init())
    return NULL;
  pthread_once(&profile_once, load_profile);
  return tsllvm_icu_resolve_base_locale(&profile, requests, request_count);
}

int32_t tsllvm_icu_display_supports_locale(const char *tag) {
  pthread_once(&profile_once, load_profile);
  return tsllvm_icu_profile_supports(&profile, tag);
}

static bool ascii_letters(const char *s) {
  for (; *s; ++s)
    if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z')))
      return false;
  return true;
}

static bool calendar_type(const char *code) {
  size_t width = 0;
  for (const char *p = code;; ++p) {
    char c = *p;
    if (!c || c == '-') {
      if (width < 3 || width > 8)
        return false;
      if (!c)
        return true;
      width = 0;
    } else {
      if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9')))
        return false;
      ++width;
    }
  }
}

static bool validate_small_code(int32_t type, const char *code, uint32_t len) {
  switch (type) {
  case TSLLVM_DISPLAY_REGION:
    if (len == 2)
      return ascii_letters(code);
    return len == 3 && strspn(code, "0123456789") == 3;
  case TSLLVM_DISPLAY_SCRIPT:
    // The pinned LocaleBuilder permits an empty script to clear its value.
    return len == 0 || (len == 4 && ascii_letters(code));
  case TSLLVM_DISPLAY_CURRENCY:
    return len == 3 && ascii_letters(code);
  case TSLLVM_DISPLAY_CALENDAR:
    return calendar_type(code);
  default:
    return true;
  }
}

static UDateTimePatternField field_name(const char *code) {
  static const struct {
    const char *name;
    UDateTimePatternField field;
  } fields[] = {
      {"era", UDATPG_ERA_FIELD},
      {"year", UDATPG_YEAR_FIELD},
      {"quarter", UDATPG_QUARTER_FIELD},
      {"month", UDATPG_MONTH_FIELD},
      {"weekOfYear", UDATPG_WEEK_OF_YEAR_FIELD},
      {"weekday", UDATPG_WEEKDAY_FIELD},
      {"day", UDATPG_DAY_FIELD},
      {"dayPeriod", UDATPG_DAYPERIOD_FIELD},
      {"hour", UDATPG_HOUR_FIELD},
      {"minute", UDATPG_MINUTE_FIELD},
      {"second", UDATPG_SECOND_FIELD},
      {"timeZoneName", UDATPG_ZONE_FIELD},
  };
  for (size_t i = 0; i < sizeof fields / sizeof *fields; ++i)
    if (strcmp(code, fields[i].name) == 0)
      return fields[i].field;
  return UDATPG_FIELD_COUNT;
}

static int32_t lookup_name(const ULocaleDisplayNames *display, int32_t type,
                           const char *code, UChar *buffer, int32_t capacity,
                           UErrorCode *status) {
  switch (type) {
  case TSLLVM_DISPLAY_LANGUAGE:
    return uldn_localeDisplayName(display, code, buffer, capacity, status);
  case TSLLVM_DISPLAY_REGION:
    return uldn_regionDisplayName(display, code, buffer, capacity, status);
  case TSLLVM_DISPLAY_SCRIPT:
    return uldn_scriptDisplayName(display, code, buffer, capacity, status);
  case TSLLVM_DISPLAY_CURRENCY:
    return uldn_keyValueDisplayName(display, "currency", code, buffer, capacity,
                                    status);
  case TSLLVM_DISPLAY_CALENDAR:
    return uldn_keyValueDisplayName(display, "calendar", code, buffer, capacity,
                                    status);
  default:
    return 0;
  }
}

static enum tsllvm_display_status lookup_field(const char *locale,
                                               const char *code, int32_t style,
                                               uint16_t **result,
                                               int32_t *length) {
  UDateTimePatternField field = field_name(code);
  if (field == UDATPG_FIELD_COUNT)
    return TSLLVM_DISPLAY_INVALID;
  const UDateTimePGDisplayWidth widths[] = {UDATPG_WIDE, UDATPG_ABBREVIATED,
                                            UDATPG_NARROW};
  UErrorCode status = U_ZERO_ERROR;
  UDateTimePatternGenerator *generator = udatpg_open(locale, &status);
  if (U_FAILURE(status)) {
    udatpg_close(generator);
    return TSLLVM_DISPLAY_ERROR;
  }
  int32_t needed = udatpg_getFieldDisplayName(generator, field, widths[style],
                                              NULL, 0, &status);
  int32_t capacity = tsllvm_icu_terminated_capacity(needed);
  if (!tsllvm_icu_preflight_ok(status) || !capacity || !needed) {
    udatpg_close(generator);
    return TSLLVM_DISPLAY_ERROR;
  }
  uint16_t *buffer = malloc((size_t)capacity * sizeof *buffer);
  status = U_ZERO_ERROR;
  if (buffer)
    *length = udatpg_getFieldDisplayName(generator, field, widths[style],
                                         buffer, capacity, &status);
  udatpg_close(generator);
  if (!buffer || U_FAILURE(status)) {
    free(buffer);
    return TSLLVM_DISPLAY_ERROR;
  }
  *result = buffer;
  return TSLLVM_DISPLAY_OK;
}

static ULocaleDisplayNames *
open_display_names(const char *locale, int32_t options, UErrorCode *status) {
  const int32_t type = options & TSLLVM_DISPLAY_TYPE_MASK;
  const int32_t style =
      (options >> TSLLVM_DISPLAY_STYLE_SHIFT) & TSLLVM_DISPLAY_STYLE_MASK;
  UDisplayContext contexts[] = {
      style == 0 ? UDISPCTX_LENGTH_FULL : UDISPCTX_LENGTH_SHORT,
      type == TSLLVM_DISPLAY_LANGUAGE && !(options & TSLLVM_DISPLAY_STANDARD)
          ? UDISPCTX_DIALECT_NAMES
          : UDISPCTX_STANDARD_NAMES,
      UDISPCTX_CAPITALIZATION_NONE,
      options & TSLLVM_DISPLAY_NO_FALLBACK ? UDISPCTX_NO_SUBSTITUTE
                                           : UDISPCTX_SUBSTITUTE,
  };
  return uldn_openForContext(locale, contexts, 4, status);
}

char *tsllvm_icu_display_resolved_locale(const char *tag, int32_t options) {
  const int32_t type = options & TSLLVM_DISPLAY_TYPE_MASK;
  char locale[ULOC_FULLNAME_CAPACITY];
  UErrorCode status = U_ZERO_ERROR;
  if (type == TSLLVM_DISPLAY_DATE_TIME_FIELD) {
    size_t length = strlen(tag);
    if (length >= sizeof locale)
      return NULL;
    memcpy(locale, tag, length + 1);
  } else {
    ULocaleDisplayNames *display = open_display_names(tag, options, &status);
    if (U_FAILURE(status) || !display) {
      uldn_close(display);
      return NULL;
    }
    const char *actual = uldn_getLocale(display);
    uloc_toLanguageTag(actual, locale, sizeof locale, false, &status);
    uldn_close(display);
    if (U_FAILURE(status) || status == U_STRING_NOT_TERMINATED_WARNING)
      return NULL;
  }
  size_t length = strlen(locale) + 1;
  char *result = malloc(length);
  if (result)
    memcpy(result, locale, length);
  return result;
}

static enum tsllvm_display_status localized_name(const char *locale,
                                                 const char *code, int32_t type,
                                                 int32_t options, int32_t style,
                                                 uint16_t **result,
                                                 int32_t *length) {
  if (type == TSLLVM_DISPLAY_DATE_TIME_FIELD)
    return lookup_field(locale, code, style, result, length);
  if (type == TSLLVM_DISPLAY_CALENDAR) {
    if (strcmp(code, "gregory") == 0)
      code = "gregorian";
    else if (strcmp(code, "ethioaa") == 0)
      code = "ethiopic-amete-alem";
  }
  const bool fallback = !(options & TSLLVM_DISPLAY_NO_FALLBACK);
  UErrorCode status = U_ZERO_ERROR;
  ULocaleDisplayNames *display = open_display_names(locale, options, &status);
  if (U_FAILURE(status) || !display) {
    uldn_close(display);
    return TSLLVM_DISPLAY_ERROR;
  }
  int32_t needed = lookup_name(display, type, code, NULL, 0, &status);
  if (!fallback && (status == U_ILLEGAL_ARGUMENT_ERROR ||
                    (U_SUCCESS(status) && needed == 0))) {
    uldn_close(display);
    return TSLLVM_DISPLAY_MISSING;
  }
  int32_t capacity = tsllvm_icu_terminated_capacity(needed);
  if (!tsllvm_icu_preflight_ok(status) || !capacity) {
    uldn_close(display);
    return TSLLVM_DISPLAY_ERROR;
  }
  uint16_t *buffer = malloc((size_t)capacity * sizeof *buffer);
  status = U_ZERO_ERROR;
  if (buffer)
    *length = lookup_name(display, type, code, buffer, capacity, &status);
  uldn_close(display);
  if (!buffer || U_FAILURE(status)) {
    free(buffer);
    return TSLLVM_DISPLAY_ERROR;
  }
  if (type == TSLLVM_DISPLAY_CURRENCY && !fallback && *length == 3 &&
      buffer[0] == (uint8_t)code[0] && buffer[1] == (uint8_t)code[1] &&
      buffer[2] == (uint8_t)code[2]) {
    free(buffer);
    return TSLLVM_DISPLAY_MISSING;
  }
  *result = buffer;
  return TSLLVM_DISPLAY_OK;
}

enum tsllvm_display_status
tsllvm_icu_display_name(const char *locale, int32_t options,
                        const uint16_t *code, uint32_t code_length,
                        uint16_t **result, int32_t *result_length) {
  *result = NULL;
  *result_length = 0;
  const int32_t type = options & TSLLVM_DISPLAY_TYPE_MASK;
  const int32_t style =
      (options >> TSLLVM_DISPLAY_STYLE_SHIFT) & TSLLVM_DISPLAY_STYLE_MASK;
  if (type < TSLLVM_DISPLAY_LANGUAGE || type > TSLLVM_DISPLAY_DATE_TIME_FIELD ||
      style > 2)
    return TSLLVM_DISPLAY_ERROR;
  if (!tsllvm_icu_init())
    return TSLLVM_DISPLAY_ERROR;
  char *tag = malloc((size_t)code_length + 1);
  if (!tag)
    return TSLLVM_DISPLAY_ERROR;
  for (uint32_t i = 0; i < code_length; ++i) {
    if (code[i] == 0 || code[i] > 127) {
      free(tag);
      return TSLLVM_DISPLAY_INVALID;
    }
    tag[i] = (char)code[i];
  }
  tag[code_length] = 0;
  if (type == TSLLVM_DISPLAY_LANGUAGE) {
    // A language identifier has no extension singleton.
    for (uint32_t i = 1; i + 2 <= code_length; ++i) {
      if (tag[i - 1] == '-' && (tag[i + 1] == '-' || tag[i + 1] == 0)) {
        free(tag);
        return TSLLVM_DISPLAY_INVALID;
      }
    }
    free(tag);
    enum tsllvm_icu_locale_status canonical =
        tsllvm_icu_locale_canonicalize(code, code_length, &tag);
    if (canonical != TSLLVM_ICU_LOCALE_OK)
      return canonical == TSLLVM_ICU_LOCALE_INVALID ? TSLLVM_DISPLAY_INVALID
                                                    : TSLLVM_DISPLAY_ERROR;
  } else if (!validate_small_code(type, tag, code_length)) {
    free(tag);
    return TSLLVM_DISPLAY_INVALID;
  }
  enum tsllvm_display_status status =
      localized_name(locale, tag, type, options, style, result, result_length);
  free(tag);
  return status;
}

enum tsllvm_display_status
tsllvm_icu_display_name_en_us(int32_t options, const uint16_t *code,
                              uint32_t code_length, uint16_t **result,
                              int32_t *result_length) {
  return tsllvm_icu_display_name("en_US", options, code, code_length, result,
                                 result_length);
}
