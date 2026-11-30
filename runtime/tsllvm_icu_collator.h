#ifndef TSLLVM_ICU_COLLATOR_H
#define TSLLVM_ICU_COLLATOR_H

#include <stdint.h>

typedef struct tsllvm_icu_collator tsllvm_icu_collator;

enum { TSLLVM_ICU_COLLATOR_SEARCH = 1 << 9 };

enum tsllvm_icu_sensitivity {
  TSLLVM_ICU_SENSITIVITY_DEFAULT,
  TSLLVM_ICU_SENSITIVITY_BASE,
  TSLLVM_ICU_SENSITIVITY_ACCENT,
  TSLLVM_ICU_SENSITIVITY_CASE,
  TSLLVM_ICU_SENSITIVITY_VARIANT,
};

enum tsllvm_icu_case_first {
  TSLLVM_ICU_CASE_FIRST_DEFAULT,
  TSLLVM_ICU_CASE_FIRST_OFF,
  TSLLVM_ICU_CASE_FIRST_UPPER,
  TSLLVM_ICU_CASE_FIRST_LOWER,
};

enum tsllvm_icu_switch {
  TSLLVM_ICU_SWITCH_DEFAULT,
  TSLLVM_ICU_SWITCH_OFF,
  TSLLVM_ICU_SWITCH_ON,
};

typedef struct {
  enum tsllvm_icu_sensitivity sensitivity;
  enum tsllvm_icu_case_first case_first;
  enum tsllvm_icu_switch numeric;
  enum tsllvm_icu_switch ignore_punctuation;
} tsllvm_icu_collation_options;

// The caller owns the collation name after a successful query.
typedef struct {
  tsllvm_icu_collation_options options;
  int32_t search;
  char *collation;
} tsllvm_icu_collator_info;

// The resolved ICU locale includes any selected collation or search tailoring.
tsllvm_icu_collator *
tsllvm_icu_collator_open(const char *locale,
                         tsllvm_icu_collation_options options);
void tsllvm_icu_collator_close(tsllvm_icu_collator *collator);
const char *tsllvm_icu_collator_tailoring(const char *locale,
                                          const char *collation);

int32_t tsllvm_icu_collator_compare(const tsllvm_icu_collator *collator,
                                    const uint16_t *left, int32_t left_length,
                                    const uint16_t *right,
                                    int32_t right_length);

int32_t tsllvm_icu_collator_en_us(int32_t flags, const char *collation,
                                  const uint16_t *left, int32_t left_length,
                                  const uint16_t *right, int32_t right_length);
int32_t tsllvm_icu_collator_at_locale(const char *locale, const uint16_t *left,
                                      int32_t left_length,
                                      const uint16_t *right,
                                      int32_t right_length);
int32_t tsllvm_icu_collator_describe(const char *locale,
                                     tsllvm_icu_collator_info *out);

#endif
