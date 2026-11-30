#ifndef TSLLVM_ICU_DISPLAY_NAMES_H
#define TSLLVM_ICU_DISPLAY_NAMES_H

#include <stdint.h>

enum tsllvm_display_type {
  TSLLVM_DISPLAY_LANGUAGE = 1,
  TSLLVM_DISPLAY_REGION,
  TSLLVM_DISPLAY_SCRIPT,
  TSLLVM_DISPLAY_CURRENCY,
  TSLLVM_DISPLAY_CALENDAR,
  TSLLVM_DISPLAY_DATE_TIME_FIELD,
};

enum tsllvm_display_status {
  TSLLVM_DISPLAY_OK,
  TSLLVM_DISPLAY_INVALID,
  TSLLVM_DISPLAY_MISSING,
  TSLLVM_DISPLAY_ERROR,
};

enum {
  TSLLVM_DISPLAY_TYPE_MASK = 7,
  TSLLVM_DISPLAY_STYLE_SHIFT = 3,
  TSLLVM_DISPLAY_STYLE_MASK = 3,
  TSLLVM_DISPLAY_NO_FALLBACK = 32,
  TSLLVM_DISPLAY_STANDARD = 64,
};

enum tsllvm_display_status
tsllvm_icu_display_name_en_us(int32_t options, const uint16_t *code,
                              uint32_t code_length, uint16_t **result,
                              int32_t *result_length);

#endif
