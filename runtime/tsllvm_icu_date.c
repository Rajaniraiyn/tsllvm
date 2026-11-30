#include "tsllvm_icu_date.h"
#include "tsllvm_icu_date_locale.h"
#include "tsllvm_icu_provider.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/ucal.h>
#include <unicode/udat.h>
#include <unicode/udatpg.h>

static UChar *match_pattern(const char *locale, const UChar *skeleton,
                            int32_t skeleton_length, int32_t *pattern_length) {
  UErrorCode status = U_ZERO_ERROR;
  UDateTimePatternGenerator *generator = udatpg_open(locale, &status);
  if (U_FAILURE(status)) {
    udatpg_close(generator);
    return NULL;
  }

  int32_t length = udatpg_getBestPatternWithOptions(
      generator, skeleton, skeleton_length, UDATPG_MATCH_HOUR_FIELD_LENGTH,
      NULL, 0, &status);
  UChar *pattern = NULL;
  if (status == U_BUFFER_OVERFLOW_ERROR && length > 0 && length < INT32_MAX) {
    status = U_ZERO_ERROR;
    pattern = malloc(((size_t)length + 1) * sizeof(*pattern));
    if (pattern)
      *pattern_length = udatpg_getBestPatternWithOptions(
          generator, skeleton, skeleton_length, UDATPG_MATCH_HOUR_FIELD_LENGTH,
          pattern, length + 1, &status);
  }
  udatpg_close(generator);
  if (U_FAILURE(status)) {
    free(pattern);
    return NULL;
  }
  return pattern;
}

static tsllvm_icu_date_format *proleptic_calendar(UDateFormat *format,
                                                  UErrorCode status) {
  if (format && U_SUCCESS(status)) {
    const UCalendar *calendar = udat_getCalendar(format);
    const char *type = ucal_getType(calendar, &status);
    if (U_SUCCESS(status) &&
        (strcmp(type, "gregorian") == 0 || strcmp(type, "iso8601") == 0)) {
      UCalendar *proleptic = ucal_clone(calendar, &status);
      if (U_SUCCESS(status)) {
        ucal_setGregorianChange(proleptic, -9007199254740992.0, &status);
        if (U_SUCCESS(status))
          udat_setCalendar(format, proleptic);
      }
      ucal_close(proleptic);
    }
  }
  if (U_FAILURE(status)) {
    udat_close(format);
    return NULL;
  }
  return (tsllvm_icu_date_format *)format;
}

static bool date_hour_field(UChar field) {
  return field == 'h' || field == 'K' || field == 'H' || field == 'k';
}

static UChar date_pattern_hour(UChar *pattern, int32_t length,
                               UChar replacement) {
  bool quoted = false;
  UChar found = 0;
  for (int32_t i = 0; i < length; ++i) {
    if (pattern[i] == '\'')
      quoted = !quoted;
    else if (!quoted && date_hour_field(pattern[i])) {
      if (!found)
        found = pattern[i];
      if (replacement)
        pattern[i] = replacement;
    }
  }
  return found;
}

static tsllvm_icu_date_format *
open_date_skeleton(const char *locale, const char *pattern_locale,
                   const uint16_t *zone, int32_t zone_length,
                   const uint16_t *skeleton, int32_t skeleton_length,
                   UChar hour) {
  if (!tsllvm_icu_init())
    return NULL;
  int32_t length;
  UChar *pattern =
      match_pattern(pattern_locale, skeleton, skeleton_length, &length);
  if (!pattern)
    return NULL;
  if (hour)
    date_pattern_hour(pattern, length, hour);

  UErrorCode status = U_ZERO_ERROR;
  UDateFormat *format = udat_open(UDAT_PATTERN, UDAT_PATTERN, locale, zone,
                                  zone_length, pattern, length, &status);
  free(pattern);
  return proleptic_calendar(format, status);
}

tsllvm_icu_date_format *
tsllvm_icu_date_open(const char *locale, const char *pattern_locale,
                     const uint16_t *zone, int32_t zone_length,
                     const uint16_t *skeleton, int32_t skeleton_length) {
  return open_date_skeleton(locale, pattern_locale, zone, zone_length, skeleton,
                            skeleton_length, 0);
}

void tsllvm_icu_date_close(tsllvm_icu_date_format *format) {
  udat_close((UDateFormat *)format);
}

void tsllvm_icu_date_normalize_spaces(uint16_t *text, int32_t length) {
  for (int32_t i = 0; i < length; ++i) {
    // Node's ICU compatibility policy keeps ASCII spaces before day periods.
    if (text[i] == 0x202f)
      text[i] = 0x20;
  }
}

uint16_t *tsllvm_icu_date_format_value(const tsllvm_icu_date_format *format,
                                       double milliseconds, int32_t *length) {
  *length = 0;
  UErrorCode status = U_ZERO_ERROR;
  int32_t needed = udat_format((const UDateFormat *)format, milliseconds, NULL,
                               0, NULL, &status);
  if (status != U_BUFFER_OVERFLOW_ERROR || needed <= 0 || needed == INT32_MAX)
    return NULL;
  uint16_t *output = malloc(((size_t)needed + 1) * sizeof(*output));
  if (!output)
    return NULL;
  status = U_ZERO_ERROR;
  int32_t written = udat_format((const UDateFormat *)format, milliseconds,
                                output, needed + 1, NULL, &status);
  if (U_FAILURE(status)) {
    free(output);
    return NULL;
  }
  tsllvm_icu_date_normalize_spaces(output, written);
  *length = written;
  return output;
}

int32_t tsllvm_icu_date_prime_default_zone(void) {
  if (!tsllvm_icu_init())
    return 0;
  UErrorCode status = U_ZERO_ERROR;
  // Prime ICU's cached default TimeZone. Its ID alone cannot recreate custom
  // POSIX zones, so the formatter must use the actual cached zone.
  ucal_getDefaultTimeZone(NULL, 0, &status);
  return U_SUCCESS(status) || status == U_BUFFER_OVERFLOW_ERROR;
}

static uint16_t *format_fields(const char *locale, double milliseconds,
                               const UChar *fields, int32_t field_count,
                               const UChar *zone, int32_t zone_length,
                               int32_t *length) {
  tsllvm_icu_date_format *format = tsllvm_icu_date_open(
      locale, locale, zone, zone_length, fields, field_count);
  if (!format)
    return NULL;
  uint16_t *result = tsllvm_icu_date_format_value(format, milliseconds, length);
  tsllvm_icu_date_close(format);
  return result;
}

uint16_t *tsllvm_icu_date_with_skeleton_en_us(const char *fields,
                                              const uint16_t *zone,
                                              int32_t zone_length,
                                              double milliseconds,
                                              int32_t *length) {
  UChar skeleton[40];
  size_t count = strlen(fields);
  if (count > sizeof skeleton / sizeof *skeleton)
    return NULL;
  for (size_t i = 0; i < count; ++i)
    skeleton[i] = (unsigned char)fields[i];
  return format_fields("en_US", milliseconds, skeleton, (int32_t)count, zone,
                       zone_length, length);
}

uint16_t *tsllvm_icu_date_with_styles_en_us(int32_t styles,
                                            const uint16_t *zone,
                                            int32_t zone_length,
                                            double milliseconds,
                                            int32_t *length) {
  return tsllvm_icu_date_with_options("en_US", "", styles, zone, zone_length,
                                      milliseconds, length);
}

static tsllvm_icu_date_format *
open_date_style(const char *locale, unsigned date, unsigned time,
                const UChar *zone, int32_t zone_length, UChar hour) {
  static const UDateFormatStyle widths[] = {UDAT_NONE, UDAT_FULL, UDAT_LONG,
                                            UDAT_MEDIUM, UDAT_SHORT};
  if (date > 4 || time > 4)
    return NULL;
  UErrorCode status = U_ZERO_ERROR;
  UDateFormat *raw = udat_open(widths[time], widths[date], locale, zone,
                               zone_length, NULL, 0, &status);
  if (!time || !hour || U_FAILURE(status))
    return proleptic_calendar(raw, status);

  int32_t size = udat_toPattern(raw, false, NULL, 0, &status);
  if (status != U_BUFFER_OVERFLOW_ERROR || size <= 0 || size == INT32_MAX) {
    udat_close(raw);
    return NULL;
  }
  UChar *pattern = malloc(((size_t)size + 1) * sizeof *pattern);
  if (!pattern) {
    udat_close(raw);
    return NULL;
  }
  status = U_ZERO_ERROR;
  int32_t length = udat_toPattern(raw, false, pattern, size + 1, &status);
  if (U_SUCCESS(status) && date_pattern_hour(pattern, length, 0) == hour) {
    free(pattern);
    return proleptic_calendar(raw, status);
  }
  udat_close(raw);
  int32_t needed = udatpg_getSkeleton(NULL, pattern, length, NULL, 0, &status);
  if (status != U_BUFFER_OVERFLOW_ERROR || needed <= 0 || needed == INT32_MAX) {
    free(pattern);
    return NULL;
  }
  UChar *fields = malloc(((size_t)needed + 1) * sizeof *fields);
  if (!fields) {
    free(pattern);
    return NULL;
  }
  status = U_ZERO_ERROR;
  length =
      udatpg_getSkeleton(NULL, pattern, length, fields, needed + 1, &status);
  free(pattern);
  int32_t count = 0;
  for (int32_t i = 0; i < length; ++i) {
    UChar field = fields[i];
    if (field != 'a' && field != 'b' && field != 'B')
      fields[count++] = date_hour_field(field) ? hour : field;
  }
  tsllvm_icu_date_format *result =
      U_SUCCESS(status) ? open_date_skeleton(locale, locale, zone, zone_length,
                                             fields, count, hour)
                        : NULL;
  free(fields);
  return result;
}

tsllvm_icu_date_format *tsllvm_icu_date_open_options(const char *locale,
                                                     const char *fields,
                                                     int32_t flags,
                                                     const uint16_t *zone,
                                                     int32_t zone_length) {
  static const UChar hours[] = {[TSLLVM_DATE_H11] = 'K',
                                [TSLLVM_DATE_H12] = 'h',
                                [TSLLVM_DATE_H23] = 'H',
                                [TSLLVM_DATE_H24] = 'k'};
  if (!tsllvm_icu_init())
    return NULL;
  unsigned cycle = (unsigned)flags >> 6;
  if (cycle >= sizeof hours / sizeof *hours)
    return NULL;
  UChar hour = hours[cycle];
  if (flags & 63)
    return open_date_style(locale, flags & 7, (flags >> 3) & 7, zone,
                           zone_length, hour);
  UChar skeleton[48];
  size_t count = strlen(fields);
  if (count > sizeof skeleton / sizeof *skeleton)
    return NULL;
  for (size_t i = 0; i < count; ++i)
    skeleton[i] = (unsigned char)fields[i];
  return open_date_skeleton(locale, locale, zone, zone_length, skeleton,
                            (int32_t)count, hour);
}

uint16_t *tsllvm_icu_date_with_options(const char *locale, const char *fields,
                                       int32_t flags, const uint16_t *zone,
                                       int32_t zone_length, double milliseconds,
                                       int32_t *length) {
  tsllvm_icu_date_format *format =
      tsllvm_icu_date_open_options(locale, fields, flags, zone, zone_length);
  if (!format)
    return NULL;
  uint16_t *result = tsllvm_icu_date_format_value(format, milliseconds, length);
  tsllvm_icu_date_close(format);
  return result;
}

uint16_t *tsllvm_icu_date_method_at_locale(const char *locale,
                                           double milliseconds, int32_t mode,
                                           int32_t *length) {
  static const struct {
    const UChar *skeleton;
    int32_t length;
  } patterns[] = {{u"yMdjms", 6}, {u"yMd", 3}, {u"jms", 3}};
  if (mode < 0 || mode >= (int32_t)(sizeof patterns / sizeof *patterns))
    return NULL;
  return format_fields(locale, milliseconds, patterns[mode].skeleton,
                       patterns[mode].length, NULL, 0, length);
}

uint16_t *tsllvm_icu_date_method_en_us(double milliseconds, int32_t mode,
                                       int32_t *length) {
  return tsllvm_icu_date_method_at_locale("en_US", milliseconds, mode, length);
}

uint16_t *tsllvm_icu_date_en_us(double milliseconds, int32_t *length) {
  return tsllvm_icu_date_method_en_us(milliseconds, 1, length);
}
