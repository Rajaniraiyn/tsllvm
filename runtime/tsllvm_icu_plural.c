#include "tsllvm_icu_plural.h"
#include "tsllvm_icu_provider.h"

#include <string.h>
#include <unicode/uenum.h>
#include <unicode/unumberformatter.h>
#include <unicode/unumberrangeformatter.h>
#include <unicode/upluralrules.h>

static int32_t plural_skeleton(const char *digits, UChar skeleton[256]) {
  size_t length = strlen(digits);
  if (length > 256 || !tsllvm_icu_init())
    return -1;
  for (size_t i = 0; i < length; ++i)
    skeleton[i] = (unsigned char)digits[i];
  return (int32_t)length;
}

static UPluralRules *open_plural_rules(const char *locale, int32_t ordinal,
                                       UErrorCode *status) {
  return uplrules_openForType(
      locale, ordinal ? UPLURAL_TYPE_ORDINAL : UPLURAL_TYPE_CARDINAL, status);
}

int32_t tsllvm_icu_plural_at_locale(const char *locale, const char *digits,
                                    int32_t ordinal, double value,
                                    uint16_t *category) {
  UChar skeleton[256];
  int32_t length = plural_skeleton(digits, skeleton);
  if (length < 0)
    return -1;

  // Pass formatted operands to ICU so its rule sees both rounding and scale.
  UErrorCode status = U_ZERO_ERROR;
  UNumberFormatter *formatter =
      unumf_openForSkeletonAndLocale(skeleton, length, locale, &status);
  UFormattedNumber *rounded = unumf_openResult(&status);
  UPluralRules *rules = open_plural_rules(locale, ordinal, &status);
  int32_t category_length = -1;
  if (U_SUCCESS(status)) {
    unumf_formatDouble(formatter, value, rounded, &status);
    category_length =
        uplrules_selectFormatted(rules, rounded, category, 8, &status);
  }
  uplrules_close(rules);
  unumf_closeResult(rounded);
  unumf_close(formatter);
  return U_SUCCESS(status) ? category_length : -1;
}

int32_t tsllvm_icu_plural_en_us(const char *digits, int32_t ordinal,
                                double value, uint16_t *category) {
  return tsllvm_icu_plural_at_locale("en_US", digits, ordinal, value, category);
}

int32_t tsllvm_icu_plural_range(const char *locale, const char *digits,
                                int32_t ordinal, double start, double end,
                                uint16_t *category) {
  UChar skeleton[256];
  int32_t length = plural_skeleton(digits, skeleton);
  if (length < 0)
    return -1;
  UErrorCode status = U_ZERO_ERROR;
  UNumberRangeFormatter *formatter =
      unumrf_openForSkeletonWithCollapseAndIdentityFallback(
          skeleton, length, UNUM_RANGE_COLLAPSE_AUTO,
          UNUM_IDENTITY_FALLBACK_APPROXIMATELY, locale, NULL, &status);
  UFormattedNumberRange *range = unumrf_openResult(&status);
  UPluralRules *rules = open_plural_rules(locale, ordinal, &status);
  int32_t category_length = -1;
  if (U_SUCCESS(status)) {
    unumrf_formatDoubleRange(formatter, start, end, range, &status);
    category_length =
        uplrules_selectForRange(rules, range, category, 8, &status);
  }
  uplrules_close(rules);
  unumrf_closeResult(range);
  unumrf_close(formatter);
  return U_SUCCESS(status) ? category_length : -1;
}

int32_t tsllvm_icu_plural_categories(const char *locale, int32_t ordinal) {
  if (!tsllvm_icu_init())
    return -1;
  UErrorCode status = U_ZERO_ERROR;
  UPluralRules *rules = open_plural_rules(locale, ordinal, &status);
  UEnumeration *keywords = uplrules_getKeywords(rules, &status);
  static const char *const categories[TSLLVM_PLURAL_CATEGORY_COUNT] = {
      [TSLLVM_PLURAL_ZERO] = "zero", [TSLLVM_PLURAL_ONE] = "one",
      [TSLLVM_PLURAL_TWO] = "two",   [TSLLVM_PLURAL_FEW] = "few",
      [TSLLVM_PLURAL_MANY] = "many", [TSLLVM_PLURAL_OTHER] = "other"};
  int32_t mask = 0;
  for (const char *keyword; (keyword = uenum_next(keywords, NULL, &status));) {
    for (unsigned i = 0; i < TSLLVM_PLURAL_CATEGORY_COUNT; ++i) {
      if (strcmp(keyword, categories[i]) == 0) {
        mask |= 1 << i;
        break;
      }
    }
  }
  uenum_close(keywords);
  uplrules_close(rules);
  return U_SUCCESS(status) ? mask : -1;
}
