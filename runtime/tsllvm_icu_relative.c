#include "tsllvm_icu_relative.h"
#include "tsllvm_icu_provider.h"

#include <stdlib.h>
#include <string.h>
#include <unicode/uloc.h>
#include <unicode/unumsys.h>
#include <unicode/ureldatefmt.h>

static UNumberFormat *relative_number_format(const char **locale, char *base,
                                             UErrorCode *status) {
  UNumberFormat *number =
      unum_open(UNUM_DECIMAL, NULL, 0, *locale, NULL, status);
  if (*status == U_MISSING_RESOURCE_ERROR) {
    unum_close(number);
    *status = U_ZERO_ERROR;
    uloc_getBaseName(*locale, base, ULOC_FULLNAME_CAPACITY, status);
    *locale = base;
    number = unum_open(UNUM_DECIMAL, NULL, 0, *locale, NULL, status);
  }
  return number;
}

char *tsllvm_icu_relative_numbering_system(const char *locale) {
  if (!tsllvm_icu_init())
    return NULL;
  UErrorCode status = U_ZERO_ERROR;
  char base[ULOC_FULLNAME_CAPACITY];
  UNumberFormat *number = relative_number_format(&locale, base, &status);
  unum_close(number);
  UNumberingSystem *system = unumsys_open(locale, &status);
  char *result = NULL;
  if (U_SUCCESS(status) && system) {
    const char *name = unumsys_getName(system);
    size_t length = strlen(name) + 1;
    result = malloc(length);
    if (result)
      memcpy(result, name, length);
  }
  unumsys_close(system);
  return result;
}

static UFormattedRelativeDateTime *relative_value(const char *locale,
                                                  double value, int32_t unit,
                                                  int32_t options) {
  static const URelativeDateTimeUnit units[TSLLVM_REL_UNIT_COUNT] = {
      [TSLLVM_REL_SECOND] = UDAT_REL_UNIT_SECOND,
      [TSLLVM_REL_MINUTE] = UDAT_REL_UNIT_MINUTE,
      [TSLLVM_REL_HOUR] = UDAT_REL_UNIT_HOUR,
      [TSLLVM_REL_DAY] = UDAT_REL_UNIT_DAY,
      [TSLLVM_REL_WEEK] = UDAT_REL_UNIT_WEEK,
      [TSLLVM_REL_MONTH] = UDAT_REL_UNIT_MONTH,
      [TSLLVM_REL_QUARTER] = UDAT_REL_UNIT_QUARTER,
      [TSLLVM_REL_YEAR] = UDAT_REL_UNIT_YEAR,
  };
  static const UDateRelativeDateTimeFormatterStyle styles[] = {
      UDAT_STYLE_LONG, UDAT_STYLE_SHORT, UDAT_STYLE_NARROW};
  unsigned style = options & 3;
  if (unit < 0 || unit >= TSLLVM_REL_UNIT_COUNT ||
      style >= sizeof styles / sizeof *styles || !tsllvm_icu_init())
    return NULL;
  UErrorCode status = U_ZERO_ERROR;
  char base[ULOC_FULLNAME_CAPACITY];
  UNumberFormat *number = relative_number_format(&locale, base, &status);
  if (U_FAILURE(status)) {
    unum_close(number);
    return NULL;
  }
  unum_setAttribute(number, UNUM_MINIMUM_GROUPING_DIGITS,
                    UNUM_MINIMUM_GROUPING_DIGITS_AUTO);
  URelativeDateTimeFormatter *format = ureldatefmt_open(
      locale, number, styles[style], UDISPCTX_CAPITALIZATION_NONE, &status);
  if (U_FAILURE(status)) {
    ureldatefmt_close(format);
    return NULL;
  }
  UFormattedRelativeDateTime *result = ureldatefmt_openResult(&status);
  if (options & 4)
    ureldatefmt_formatToResult(format, value, units[unit], result, &status);
  else
    ureldatefmt_formatNumericToResult(format, value, units[unit], result,
                                      &status);
  ureldatefmt_close(format);
  if (U_FAILURE(status)) {
    ureldatefmt_closeResult(result);
    return NULL;
  }
  return result;
}

uint16_t *tsllvm_icu_relative_at_locale(const char *locale, double value,
                                        int32_t unit, int32_t options,
                                        int32_t *length) {
  UFormattedRelativeDateTime *result =
      relative_value(locale, value, unit, options);
  if (!result)
    return NULL;
  UErrorCode status = U_ZERO_ERROR;
  const UFormattedValue *formatted = ureldatefmt_resultAsValue(result, &status);
  const UChar *text = ufmtval_getString(formatted, length, &status);
  uint16_t *copy = NULL;
  if (U_SUCCESS(status) && *length > 0) {
    size_t bytes = (size_t)*length * sizeof *copy;
    copy = malloc(bytes);
    if (copy)
      memcpy(copy, text, bytes);
  }
  ureldatefmt_closeResult(result);
  return copy;
}

uint16_t *tsllvm_icu_relative_en_us(double value, int32_t unit, int32_t options,
                                    int32_t *length) {
  return tsllvm_icu_relative_at_locale("en_US", value, unit, options, length);
}

static int32_t relative_part_kind(int32_t field) {
  switch (field) {
  case UNUM_INTEGER_FIELD:
    return TSLLVM_REL_PART_INTEGER;
  case UNUM_GROUPING_SEPARATOR_FIELD:
    return TSLLVM_REL_PART_GROUP;
  case UNUM_DECIMAL_SEPARATOR_FIELD:
    return TSLLVM_REL_PART_DECIMAL;
  case UNUM_FRACTION_FIELD:
    return TSLLVM_REL_PART_FRACTION;
  default:
    return -1;
  }
}

static int32_t append_relative_integer(const UFormattedValue *value,
                                       const UChar *text, int32_t start,
                                       int32_t end,
                                       tsllvm_icu_relative_part_callback append,
                                       void *context, UErrorCode *status) {
  UConstrainedFieldPosition *group = ucfpos_open(status);
  ucfpos_constrainField(group, UFIELD_CATEGORY_NUMBER,
                        UNUM_GROUPING_SEPARATOR_FIELD, status);
  int32_t valid = 1;
  while (ufmtval_nextPosition(value, group, status) && U_SUCCESS(*status)) {
    int32_t begin, limit;
    ucfpos_getIndexes(group, &begin, &limit, status);
    if (U_FAILURE(*status) || begin < start || limit > end ||
        !append(context, TSLLVM_REL_PART_INTEGER, text + start,
                begin - start) ||
        !append(context, TSLLVM_REL_PART_GROUP, text + begin, limit - begin)) {
      valid = 0;
      break;
    }
    start = limit;
  }
  ucfpos_close(group);
  return valid && U_SUCCESS(*status) &&
         append(context, TSLLVM_REL_PART_INTEGER, text + start, end - start);
}

int32_t tsllvm_icu_relative_parts_at_locale(
    const char *locale, double value, int32_t unit, int32_t options,
    tsllvm_icu_relative_part_callback append, void *context) {
  UFormattedRelativeDateTime *result =
      relative_value(locale, value, unit, options);
  if (!result)
    return 0;
  UErrorCode status = U_ZERO_ERROR;
  const UFormattedValue *formatted = ureldatefmt_resultAsValue(result, &status);
  int32_t length = 0;
  const UChar *text = ufmtval_getString(formatted, &length, &status);
  UConstrainedFieldPosition *position = ucfpos_open(&status);
  ucfpos_constrainCategory(position, UFIELD_CATEGORY_NUMBER, &status);
  int32_t end = 0, valid = 1;
  while (ufmtval_nextPosition(formatted, position, &status) &&
         U_SUCCESS(status)) {
    int32_t part = relative_part_kind(ucfpos_getField(position, &status));
    if (part == TSLLVM_REL_PART_GROUP)
      continue;
    int32_t start, limit;
    ucfpos_getIndexes(position, &start, &limit, &status);
    if (U_FAILURE(status) || part < 0 ||
        (start > end &&
         !append(context, TSLLVM_REL_PART_LITERAL, text + end, start - end))) {
      valid = 0;
      break;
    }
    valid = part == TSLLVM_REL_PART_INTEGER
                ? append_relative_integer(formatted, text, start, limit, append,
                                          context, &status)
                : append(context, part, text + start, limit - start);
    if (!valid)
      break;
    end = limit;
  }
  if (valid && U_SUCCESS(status) && end < length)
    valid = append(context, TSLLVM_REL_PART_LITERAL, text + end, length - end);
  ucfpos_close(position);
  ureldatefmt_closeResult(result);
  return valid && U_SUCCESS(status);
}

int32_t
tsllvm_icu_relative_parts_en_us(double value, int32_t unit, int32_t options,
                                tsllvm_icu_relative_part_callback append,
                                void *context) {
  return tsllvm_icu_relative_parts_at_locale("en_US", value, unit, options,
                                             append, context);
}
