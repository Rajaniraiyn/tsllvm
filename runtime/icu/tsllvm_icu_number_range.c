#include "tsllvm_icu_number_range.h"
#include "tsllvm_icu_number_fields.h"
#include "tsllvm_icu_provider.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/uloc.h>
#include <unicode/unumberformatter.h>
#include <unicode/unumberrangeformatter.h>
#include <unicode/unumsys.h>

static void icu_range_locale(const char *tag, char id[ULOC_FULLNAME_CAPACITY],
                             UErrorCode *status) {
  int32_t parsed = 0;
  uloc_forLanguageTag(tag, id, ULOC_FULLNAME_CAPACITY, &parsed, status);
  if ((size_t)parsed != strlen(tag) ||
      *status == U_STRING_NOT_TERMINATED_WARNING)
    *status = U_ILLEGAL_ARGUMENT_ERROR;
}

static UNumberRangeFormatter *open_range(const char *effective_locale,
                                         const char *public_locale,
                                         const char *skeleton,
                                         UErrorCode *status) {
  char effective[ULOC_FULLNAME_CAPACITY];
  char visible[ULOC_FULLNAME_CAPACITY];
  icu_range_locale(effective_locale, effective, status);
  icu_range_locale(public_locale, visible, status);
  if (U_FAILURE(*status))
    return NULL;
  UNumberingSystem *system = unumsys_open(effective, status);
  const char *system_name =
      U_SUCCESS(*status) && system ? unumsys_getName(system) : NULL;
  // Node serializes adopted non-Latin symbols into the formatter skeleton
  // before constructing its range formatter with the public locale.
  bool explicit_system = system_name && strcmp(system_name, "latn") != 0;
  size_t length = strlen(skeleton);
  size_t capacity = length + (explicit_system ? 18 + strlen(system_name) : 0);
  UChar *units = malloc(capacity * sizeof *units);
  if (!units) {
    unumsys_close(system);
    *status = U_MEMORY_ALLOCATION_ERROR;
    return NULL;
  }
  for (size_t i = 0; i < length; ++i)
    units[i] = (unsigned char)skeleton[i];
  if (explicit_system) {
    const char token[] = " numbering-system/";
    for (size_t i = 0; i < sizeof token - 1; ++i)
      units[length++] = (unsigned char)token[i];
    for (const char *name = system_name; *name; ++name)
      units[length++] = (unsigned char)*name;
  }
  unumsys_close(system);
  UNumberRangeFormatter *formatter =
      unumrf_openForSkeletonWithCollapseAndIdentityFallback(
          units, (int32_t)length, UNUM_RANGE_COLLAPSE_AUTO,
          UNUM_IDENTITY_FALLBACK_APPROXIMATELY, visible, NULL, status);
  free(units);
  return formatter;
}

static void exact_range_decimal(tsllvm_icu_range_endpoint *value,
                                char buffer[32], UErrorCode *status) {
  if (value->decimal || U_FAILURE(*status))
    return;
  if (value->number == 0 || isinf(value->number)) {
    if (value->number == 0)
      value->decimal = signbit(value->number) ? "-0" : "0";
    else
      value->decimal = signbit(value->number) ? "-Infinity" : "Infinity";
    value->decimal_length = (int32_t)strlen(value->decimal);
    return;
  }
  // Ask ICU for its own DecimalQuantity rendering so mixed decimal/double
  // ranges use the same double conversion as the scalar native formatter.
  UNumberFormatter *formatter = unumf_openForSkeletonAndLocale(
      u"precision-unlimited", -1, "en-US", status);
  UFormattedNumber *rounded = unumf_openResult(status);
  unumf_formatDouble(formatter, value->number, rounded, status);
  int32_t length = unumf_resultToDecimalNumber(rounded, buffer, 32, status);
  if (U_SUCCESS(*status)) {
    value->decimal = buffer;
    value->decimal_length = length;
  }
  unumf_closeResult(rounded);
  unumf_close(formatter);
}

int32_t tsllvm_icu_number_range(const char *effective_locale,
                                const char *public_locale, const char *skeleton,
                                const tsllvm_icu_range_endpoint *start,
                                const tsllvm_icu_range_endpoint *end,
                                int32_t parts,
                                tsllvm_icu_number_part_callback append,
                                void *context) {
  if (!tsllvm_icu_init())
    return 0;
  UErrorCode status = U_ZERO_ERROR;
  UNumberRangeFormatter *formatter =
      open_range(effective_locale, public_locale, skeleton, &status);
  UFormattedNumberRange *range = unumrf_openResult(&status);
  if (U_SUCCESS(status)) {
    if (!start->decimal && !end->decimal) {
      unumrf_formatDoubleRange(formatter, start->number, end->number, range,
                               &status);
    } else {
      tsllvm_icu_range_endpoint a = *start, b = *end;
      char first[32], second[32];
      exact_range_decimal(&a, first, &status);
      exact_range_decimal(&b, second, &status);
      unumrf_formatDecimalRange(formatter, a.decimal, a.decimal_length,
                                b.decimal, b.decimal_length, range, &status);
    }
  }
  const UFormattedValue *formatted = unumrf_resultAsValue(range, &status);
  bool valid = false;
  if (U_SUCCESS(status)) {
    if (parts) {
      valid = tsllvm_icu_number_fields(formatted, skeleton, false, true, append,
                                       context, &status);
    } else {
      int32_t length;
      const UChar *text = ufmtval_getString(formatted, &length, &status);
      valid = U_SUCCESS(status) && append(context, NULL, text, length, NULL);
    }
  }
  unumrf_closeResult(range);
  unumrf_close(formatter);
  return valid;
}
