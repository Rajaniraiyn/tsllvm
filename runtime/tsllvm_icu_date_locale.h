#ifndef TSLLVM_ICU_DATE_LOCALE_H
#define TSLLVM_ICU_DATE_LOCALE_H

#include <stddef.h>
#include <stdint.h>

enum {
  TSLLVM_DATE_H11 = 1,
  TSLLVM_DATE_H12,
  TSLLVM_DATE_H23,
  TSLLVM_DATE_H24,
  TSLLVM_DATE_USE_HOUR12,
  TSLLVM_DATE_USE_HOUR24
};

char *tsllvm_icu_resolve_date_locale(const char *const *requests,
                                     size_t request_count);
int32_t tsllvm_icu_date_supports_locale(const char *tag);
char *tsllvm_icu_configure_date_locale(const char *const *requests,
                                       size_t count, const char *calendar,
                                       const char *numbering_system,
                                       int32_t *hour_cycle,
                                       char **public_locale);
uint16_t *tsllvm_icu_date_at_locale(const char *locale, double milliseconds,
                                    int32_t *length);

#endif
