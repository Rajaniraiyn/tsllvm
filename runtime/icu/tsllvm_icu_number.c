// Built with the pinned ICU provider. The ABI uses native strings and numbers
#include "tsllvm_icu_buffer.h"
// so JS evaluation, option reads and object layout stay in the runtime.
#include "tsllvm_icu_number.h"
#include "tsllvm_icu_provider.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/uloc.h>
#include <unicode/unumberformatter.h>

static const char default_number_skeleton[] = ".### rounding-mode-half-up";

tsllvm_icu_number_format *tsllvm_icu_number_open(const char *locale,
                                                 const char *skeleton) {
  if (!tsllvm_icu_init())
    return NULL;
  size_t length = strlen(skeleton);
  if (length > INT32_MAX)
    return NULL;
  UChar *units = malloc((length ? length : 1) * sizeof *units);
  if (!units)
    return NULL;
  for (size_t i = 0; i < length; ++i)
    units[i] = (unsigned char)skeleton[i];
  UErrorCode status = U_ZERO_ERROR;
  UNumberFormatter *formatter =
      unumf_openForSkeletonAndLocale(units, (int32_t)length, locale, &status);
  free(units);
  if (U_FAILURE(status)) {
    unumf_close(formatter);
    return NULL;
  }
  return (tsllvm_icu_number_format *)formatter;
}

void tsllvm_icu_number_close(tsllvm_icu_number_format *format) {
  unumf_close((UNumberFormatter *)format);
}

static uint16_t *take_result(UFormattedNumber *result, UErrorCode status,
                             int32_t *length) {
  *length = 0;
  uint16_t *output = NULL;
  if (U_SUCCESS(status)) {
    int32_t size = unumf_resultToString(result, NULL, 0, &status);
    if (tsllvm_icu_preflight_ok(status)) {
      status = U_ZERO_ERROR;
      output = malloc((size_t)(size ? size : 1) * sizeof *output);
      if (output) {
        *length = unumf_resultToString(result, output, size, &status);
        if (U_FAILURE(status)) {
          free(output);
          output = NULL;
          *length = 0;
        }
      }
    }
  }
  unumf_closeResult(result);
  return output;
}

uint16_t *tsllvm_icu_number_double(const tsllvm_icu_number_format *format,
                                   double value, int32_t *length) {
  UErrorCode status = U_ZERO_ERROR;
  UFormattedNumber *result = unumf_openResult(&status);
  unumf_formatDouble((const UNumberFormatter *)format, value, result, &status);
  return take_result(result, status, length);
}

uint16_t *tsllvm_icu_number_decimal(const tsllvm_icu_number_format *format,
                                    const char *decimal, int32_t size,
                                    int32_t *length) {
  UErrorCode status = U_ZERO_ERROR;
  UFormattedNumber *result = unumf_openResult(&status);
  unumf_formatDecimal((const UNumberFormatter *)format, decimal, size, result,
                      &status);
  return take_result(result, status, length);
}

uint16_t *tsllvm_icu_number_en_us(double value, const char *decimal,
                                  int32_t size, int32_t *length) {
  return tsllvm_icu_number_with_skeleton_en_us(NULL, value, decimal, size,
                                               length);
}

static uint16_t *format_number(tsllvm_icu_number_format *formatter,
                               double value, const char *decimal, int32_t size,
                               int32_t *length) {
  if (!formatter)
    return NULL;
  uint16_t *result =
      decimal ? tsllvm_icu_number_decimal(formatter, decimal, size, length)
              : tsllvm_icu_number_double(formatter, value, length);
  tsllvm_icu_number_close(formatter);
  return result;
}

tsllvm_icu_number_format *tsllvm_icu_number_open_en_us(const char *skeleton) {
  return tsllvm_icu_number_open("en-US",
                                skeleton ? skeleton : default_number_skeleton);
}

uint16_t *tsllvm_icu_number_with_skeleton_en_us(const char *skeleton,
                                                double value,
                                                const char *decimal,
                                                int32_t size, int32_t *length) {
  return format_number(tsllvm_icu_number_open_en_us(skeleton), value, decimal,
                       size, length);
}

tsllvm_icu_number_format *
tsllvm_icu_number_open_at_locale(const char *locale, const char *skeleton) {
  UErrorCode status = U_ZERO_ERROR;
  char id[ULOC_FULLNAME_CAPACITY];
  int32_t parsed = 0;
  uloc_forLanguageTag(locale, id, sizeof id, &parsed, &status);
  if (U_FAILURE(status) || status == U_STRING_NOT_TERMINATED_WARNING ||
      (size_t)parsed != strlen(locale))
    return NULL;
  const char *digits = skeleton ? skeleton : default_number_skeleton;
  char numbering_system[9];
  status = U_ZERO_ERROR;
  int32_t width = uloc_getKeywordValue(id, "numbers", numbering_system,
                                       sizeof numbering_system, &status);
  if (width == 0 && U_SUCCESS(status))
    width = uloc_getKeywordValue(id, "nu", numbering_system,
                                 sizeof numbering_system, &status);
  if (U_FAILURE(status) || status == U_STRING_NOT_TERMINATED_WARNING)
    return NULL;
  if (width == 0)
    return tsllvm_icu_number_open(id, digits);
  size_t capacity = strlen(digits) + sizeof " numbering-system/" + width;
  char *with_numbering_system = malloc(capacity);
  if (!with_numbering_system)
    return NULL;
  snprintf(with_numbering_system, capacity, "%s numbering-system/%s", digits,
           numbering_system);
  tsllvm_icu_number_format *result =
      tsllvm_icu_number_open(id, with_numbering_system);
  free(with_numbering_system);
  return result;
}

uint16_t *tsllvm_icu_number_at_locale(const char *locale, const char *skeleton,
                                      double value, const char *decimal,
                                      int32_t size, int32_t *length) {
  return format_number(tsllvm_icu_number_open_at_locale(locale, skeleton),
                       value, decimal, size, length);
}
