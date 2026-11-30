#include "tsllvm_icu_relative.h"
#include "tsllvm_icu_provider.h"

#include <stdlib.h>
#include <string.h>
#include <unicode/uloc.h>
#include <unicode/ureldatefmt.h>

uint16_t *tsllvm_icu_relative_at_locale(const char *locale, double value,
                                        int32_t unit, int32_t options,
                                        int32_t *length) {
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
  UNumberFormat *number =
      unum_open(UNUM_DECIMAL, NULL, 0, locale, NULL, &status);
  char base[ULOC_FULLNAME_CAPACITY];
  if (status == U_MISSING_RESOURCE_ERROR) {
    unum_close(number);
    status = U_ZERO_ERROR;
    uloc_getBaseName(locale, base, sizeof base, &status);
    locale = base;
    number = unum_open(UNUM_DECIMAL, NULL, 0, locale, NULL, &status);
  }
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
  ureldatefmt_close(format);
  return copy;
}

uint16_t *tsllvm_icu_relative_en_us(double value, int32_t unit, int32_t options,
                                    int32_t *length) {
  return tsllvm_icu_relative_at_locale("en_US", value, unit, options, length);
}
