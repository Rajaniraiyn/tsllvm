#ifndef TSLLVM_ICU_DATE_LOCALE_H
#define TSLLVM_ICU_DATE_LOCALE_H

#include <stddef.h>
#include <stdint.h>

char *tsllvm_icu_resolve_date_locale(const char *const *requests,
                                     size_t request_count);
int32_t tsllvm_icu_date_supports_locale(const char *tag);
uint16_t *tsllvm_icu_date_at_locale(const char *locale, double milliseconds,
                                    int32_t *length);

#endif
