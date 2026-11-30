#include "tsllvm_icu_plural.h"
#include "tsllvm_icu_provider.h"

#include <string.h>
#include <unicode/unumberformatter.h>
#include <unicode/upluralrules.h>

int32_t tsllvm_icu_plural_at_locale(const char *locale, const char *digits,
                                    int32_t ordinal, double value,
                                    uint16_t *category) {
  UChar skeleton[256];
  size_t length = strlen(digits);
  if (length > sizeof skeleton / sizeof *skeleton || !tsllvm_icu_init())
    return -1;
  for (size_t i = 0; i < length; ++i)
    skeleton[i] = (unsigned char)digits[i];

  // Pass formatted operands to ICU so its rule sees both rounding and scale.
  UErrorCode status = U_ZERO_ERROR;
  UNumberFormatter *formatter = unumf_openForSkeletonAndLocale(
      skeleton, (int32_t)length, locale, &status);
  UFormattedNumber *rounded = unumf_openResult(&status);
  UPluralRules *rules = uplrules_openForType(
      locale, ordinal ? UPLURAL_TYPE_ORDINAL : UPLURAL_TYPE_CARDINAL, &status);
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
