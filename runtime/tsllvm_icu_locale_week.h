#ifndef TSLLVM_ICU_LOCALE_WEEK_H
#define TSLLVM_ICU_LOCALE_WEEK_H

#include <stdint.h>

typedef struct {
  uint8_t first_day;
  uint8_t weekend;
} tsllvm_icu_locale_week_info;

int32_t tsllvm_icu_locale_week(const char *tag,
                               tsllvm_icu_locale_week_info *out);

#endif
