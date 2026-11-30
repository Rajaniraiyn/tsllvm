#include "tsllvm_icu_plural.h"
#include "tsllvm_icu_provider.h"

#include <unicode/unumberformatter.h>
#include <unicode/upluralrules.h>

int32_t tsllvm_icu_plural_en_us(double value, uint16_t *category) {
  if (!tsllvm_icu_init())
    return -1;

  // The default ECMA-402 digit options round to at most three places.
  // Pass formatted operands to ICU so its rule sees both rounding and scale.
  const UChar skeleton[] = u".### rounding-mode-half-up";
  UErrorCode status = U_ZERO_ERROR;
  UNumberFormatter *formatter =
      unumf_openForSkeletonAndLocale(skeleton, -1, "en_US", &status);
  UFormattedNumber *rounded = unumf_openResult(&status);
  UPluralRules *rules =
      uplrules_openForType("en_US", UPLURAL_TYPE_CARDINAL, &status);
  int32_t length = -1;
  if (U_SUCCESS(status)) {
    unumf_formatDouble(formatter, value, rounded, &status);
    length = uplrules_selectFormatted(rules, rounded, category, 8, &status);
  }
  uplrules_close(rules);
  unumf_closeResult(rounded);
  unumf_close(formatter);
  return U_SUCCESS(status) ? length : -1;
}
