#include "tsllvm_icu_date_parts.h"
#include "tsllvm_icu_buffer.h"

#include <stdbool.h>
#include <stdlib.h>
#include <unicode/udat.h>
#include <unicode/ufieldpositer.h>

const char *tsllvm_icu_date_field_name(int32_t field) {
  switch (field) {
  case -1:
    return "literal";
  case UDAT_YEAR_FIELD:
  case UDAT_EXTENDED_YEAR_FIELD:
    return "year";
  case UDAT_YEAR_NAME_FIELD:
    return "yearName";
  case UDAT_RELATED_YEAR_FIELD:
    return "relatedYear";
  case UDAT_MONTH_FIELD:
  case UDAT_STANDALONE_MONTH_FIELD:
    return "month";
  case UDAT_DATE_FIELD:
    return "day";
  case UDAT_HOUR_OF_DAY1_FIELD:
  case UDAT_HOUR_OF_DAY0_FIELD:
  case UDAT_HOUR1_FIELD:
  case UDAT_HOUR0_FIELD:
    return "hour";
  case UDAT_MINUTE_FIELD:
    return "minute";
  case UDAT_SECOND_FIELD:
    return "second";
  case UDAT_DAY_OF_WEEK_FIELD:
  case UDAT_DOW_LOCAL_FIELD:
  case UDAT_STANDALONE_DAY_FIELD:
    return "weekday";
  case UDAT_AM_PM_FIELD:
  case UDAT_AM_PM_MIDNIGHT_NOON_FIELD:
  case UDAT_FLEXIBLE_DAY_PERIOD_FIELD:
    return "dayPeriod";
  case UDAT_TIMEZONE_FIELD:
  case UDAT_TIMEZONE_RFC_FIELD:
  case UDAT_TIMEZONE_GENERIC_FIELD:
  case UDAT_TIMEZONE_SPECIAL_FIELD:
  case UDAT_TIMEZONE_LOCALIZED_GMT_OFFSET_FIELD:
  case UDAT_TIMEZONE_ISO_FIELD:
  case UDAT_TIMEZONE_ISO_LOCAL_FIELD:
    return "timeZoneName";
  case UDAT_ERA_FIELD:
    return "era";
  case UDAT_FRACTIONAL_SECOND_FIELD:
    return "fractionalSecond";
  default:
    return NULL;
  }
}

static bool emit_date_fields(const UChar *text, int32_t length,
                             UFieldPositionIterator *fields,
                             tsllvm_icu_date_part_callback append,
                             void *context, const char *source) {
  int32_t offset = 0, begin, end, field;
  while ((field = ufieldpositer_next(fields, &begin, &end)) >= 0) {
    if (begin < 0 || end < begin || end > length)
      return false;
    if (offset < begin &&
        !append(context, "literal", text + offset, begin - offset, source))
      return false;
    const char *type = tsllvm_icu_date_field_name(field);
    if (!type || !append(context, type, text + begin, end - begin, source))
      return false;
    offset = end;
  }
  return offset == length ||
         append(context, "literal", text + offset, length - offset, source);
}

int32_t tsllvm_icu_date_emit_parts(tsllvm_icu_date_format *format,
                                   double milliseconds,
                                   tsllvm_icu_date_part_callback append,
                                   void *context, const char *source) {
  UDateFormat *raw = (UDateFormat *)format;
  UErrorCode status = U_ZERO_ERROR;
  int32_t size = udat_format(raw, milliseconds, NULL, 0, NULL, &status);
  int32_t capacity = tsllvm_icu_preflight_capacity(status, size);
  if (!capacity) {
    return 0;
  }
  UChar *text = malloc((size_t)capacity * sizeof *text);
  if (!text) {
    return 0;
  }
  status = U_ZERO_ERROR;
  UFieldPositionIterator *positions = ufieldpositer_open(&status);
  int32_t length = udat_formatForFields(raw, milliseconds, text, capacity,
                                        positions, &status);
  bool valid = false;
  if (U_SUCCESS(status) && length >= 0 && length <= size) {
    tsllvm_icu_date_normalize_spaces(text, length);
    valid = emit_date_fields(text, length, positions, append, context, source);
  }
  ufieldpositer_close(positions);
  free(text);
  return valid;
}

int32_t tsllvm_icu_date_parts(const char *locale, const char *fields,
                              int32_t flags, const uint16_t *zone,
                              int32_t zone_length, double milliseconds,
                              tsllvm_icu_date_part_callback append,
                              void *context) {
  tsllvm_icu_date_format *format =
      tsllvm_icu_date_open_options(locale, fields, flags, zone, zone_length);
  if (!format)
    return 0;
  int32_t valid =
      tsllvm_icu_date_emit_parts(format, milliseconds, append, context, NULL);
  tsllvm_icu_date_close(format);
  return valid;
}
