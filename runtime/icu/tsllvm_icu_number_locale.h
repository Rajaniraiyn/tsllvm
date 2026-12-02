#ifndef TSLLVM_ICU_NUMBER_LOCALE_H
#define TSLLVM_ICU_NUMBER_LOCALE_H

#include <stddef.h>
#include <stdint.h>

// The request list is already canonical and deduplicated. Returns an owned
// language tag containing only the selected numbering-system extension.
char *tsllvm_icu_resolve_number_locale(const char *const *requests,
                                       size_t request_count);
char *tsllvm_icu_configure_number_locale(const char *const *requests,
                                         size_t request_count,
                                         const char *numbering_system,
                                         char **public_locale);
int32_t tsllvm_icu_currency_digits(const uint16_t *currency);
int32_t tsllvm_icu_numbering_system(const char *locale, char out[9]);
int32_t tsllvm_icu_number_supports_locale(const char *tag);

#endif
