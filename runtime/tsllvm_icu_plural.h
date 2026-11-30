#ifndef TSLLVM_ICU_PLURAL_H
#define TSLLVM_ICU_PLURAL_H

#include <stdint.h>

enum {
  TSLLVM_PLURAL_ZERO,
  TSLLVM_PLURAL_ONE,
  TSLLVM_PLURAL_TWO,
  TSLLVM_PLURAL_FEW,
  TSLLVM_PLURAL_MANY,
  TSLLVM_PLURAL_OTHER,
  TSLLVM_PLURAL_CATEGORY_COUNT
};

// Takes an output buffer with room for eight UTF-16 units.
// Returns the category length, or -1 on provider failure.
int32_t tsllvm_icu_plural_en_us(const char *digits, int32_t ordinal,
                                double value, uint16_t *category);
int32_t tsllvm_icu_plural_at_locale(const char *locale, const char *digits,
                                    int32_t ordinal, double value,
                                    uint16_t *category);
int32_t tsllvm_icu_plural_range(const char *locale, const char *digits,
                                int32_t ordinal, double start, double end,
                                uint16_t *category);
int32_t tsllvm_icu_plural_categories(const char *locale, int32_t ordinal);

#endif
