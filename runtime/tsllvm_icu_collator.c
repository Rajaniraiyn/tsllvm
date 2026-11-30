#include "tsllvm_icu_collator.h"
#include "tsllvm_icu_provider.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <unicode/ucol.h>
#include <unicode/uenum.h>
#include <unicode/uloc.h>

tsllvm_icu_collator *
tsllvm_icu_collator_open(const char *locale,
                         tsllvm_icu_collation_options options) {
  if (!tsllvm_icu_init())
    return NULL;
  UErrorCode status = U_ZERO_ERROR;
  UCollator *collator = ucol_open(locale, &status);
  if (U_FAILURE(status)) {
    ucol_close(collator);
    return NULL;
  }
  ucol_setAttribute(collator, UCOL_NORMALIZATION_MODE, UCOL_ON, &status);

  switch (options.sensitivity) {
  case TSLLVM_ICU_SENSITIVITY_DEFAULT:
    break;
  case TSLLVM_ICU_SENSITIVITY_BASE:
    ucol_setStrength(collator, UCOL_PRIMARY);
    break;
  case TSLLVM_ICU_SENSITIVITY_ACCENT:
    ucol_setStrength(collator, UCOL_SECONDARY);
    break;
  case TSLLVM_ICU_SENSITIVITY_CASE:
    ucol_setStrength(collator, UCOL_PRIMARY);
    ucol_setAttribute(collator, UCOL_CASE_LEVEL, UCOL_ON, &status);
    break;
  case TSLLVM_ICU_SENSITIVITY_VARIANT:
    ucol_setStrength(collator, UCOL_TERTIARY);
    break;
  }
  switch (options.case_first) {
  case TSLLVM_ICU_CASE_FIRST_DEFAULT:
    break;
  case TSLLVM_ICU_CASE_FIRST_OFF:
    ucol_setAttribute(collator, UCOL_CASE_FIRST, UCOL_OFF, &status);
    break;
  case TSLLVM_ICU_CASE_FIRST_UPPER:
    ucol_setAttribute(collator, UCOL_CASE_FIRST, UCOL_UPPER_FIRST, &status);
    break;
  case TSLLVM_ICU_CASE_FIRST_LOWER:
    ucol_setAttribute(collator, UCOL_CASE_FIRST, UCOL_LOWER_FIRST, &status);
    break;
  }
  if (options.numeric != TSLLVM_ICU_SWITCH_DEFAULT) {
    ucol_setAttribute(
        collator, UCOL_NUMERIC_COLLATION,
        options.numeric == TSLLVM_ICU_SWITCH_ON ? UCOL_ON : UCOL_OFF, &status);
  }
  if (options.ignore_punctuation != TSLLVM_ICU_SWITCH_DEFAULT) {
    ucol_setAttribute(collator, UCOL_ALTERNATE_HANDLING,
                      options.ignore_punctuation == TSLLVM_ICU_SWITCH_ON
                          ? UCOL_SHIFTED
                          : UCOL_NON_IGNORABLE,
                      &status);
  }
  if (U_FAILURE(status)) {
    ucol_close(collator);
    return NULL;
  }
  return (tsllvm_icu_collator *)collator;
}

void tsllvm_icu_collator_close(tsllvm_icu_collator *collator) {
  ucol_close((UCollator *)collator);
}

int32_t tsllvm_icu_collator_compare(const tsllvm_icu_collator *collator,
                                    const uint16_t *left, int32_t left_length,
                                    const uint16_t *right,
                                    int32_t right_length) {
  return ucol_strcoll((const UCollator *)collator, left, left_length, right,
                      right_length);
}

const char *tsllvm_icu_collator_tailoring(const char *locale,
                                          const char *collation) {
  if (!collation || strcmp(collation, "standard") == 0 ||
      strcmp(collation, "search") == 0 || !tsllvm_icu_init())
    return NULL;
  const char *type = uloc_toLegacyType("collation", collation);
  if (!type)
    return NULL;
  UErrorCode status = U_ZERO_ERROR;
  UEnumeration *values =
      ucol_getKeywordValuesForLocale("collation", locale, false, &status);
  const char *item;
  bool supported = false;
  while ((item = uenum_next(values, NULL, &status))) {
    if (strcmp(type, item) == 0) {
      supported = true;
      break;
    }
  }
  uenum_close(values);
  return supported && U_SUCCESS(status) ? type : NULL;
}

static const char *tailoring_en_us(int32_t flags, const char *collation,
                                   char locale[64]) {
  if (flags & (1 << 9))
    return "en_US@collation=search";
  const char *type = tsllvm_icu_collator_tailoring("en_US", collation);
  if (!type)
    return "en_US";
  int length = snprintf(locale, 64, "en_US@collation=%s", type);
  return length >= 0 && length < 64 ? locale : "en_US";
}

static int32_t compare_locale(const char *locale,
                              tsllvm_icu_collation_options options,
                              const uint16_t *left, int32_t left_length,
                              const uint16_t *right, int32_t right_length) {
  tsllvm_icu_collator *collator = tsllvm_icu_collator_open(locale, options);
  if (!collator)
    return INT32_MIN;
  int32_t result = tsllvm_icu_collator_compare(collator, left, left_length,
                                               right, right_length);
  tsllvm_icu_collator_close(collator);
  return result;
}

int32_t tsllvm_icu_collator_en_us(int32_t flags, const char *collation,
                                  const uint16_t *left, int32_t left_length,
                                  const uint16_t *right, int32_t right_length) {
  tsllvm_icu_collation_options options = {
      .sensitivity = flags & 7,
      .case_first = (flags >> 3) & 3,
      .numeric = (flags >> 5) & 3,
      .ignore_punctuation = (flags >> 7) & 3,
  };
  if (!(flags & (1 << 9)) && !options.sensitivity)
    options.sensitivity = TSLLVM_ICU_SENSITIVITY_VARIANT;
  char locale[64];
  return compare_locale(tailoring_en_us(flags, collation, locale), options,
                        left, left_length, right, right_length);
}

int32_t tsllvm_icu_collator_at_locale(const char *locale, const uint16_t *left,
                                      int32_t left_length,
                                      const uint16_t *right,
                                      int32_t right_length) {
  tsllvm_icu_collation_options options = {.sensitivity =
                                              TSLLVM_ICU_SENSITIVITY_VARIANT};
  return compare_locale(locale, options, left, left_length, right,
                        right_length);
}
