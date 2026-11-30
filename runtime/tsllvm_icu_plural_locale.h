#ifndef TSLLVM_ICU_PLURAL_LOCALE_H
#define TSLLVM_ICU_PLURAL_LOCALE_H

#include <stddef.h>
#include <stdint.h>

char *tsllvm_icu_resolve_plural_locale(const char *const *requests,
                                       size_t request_count);
int32_t tsllvm_icu_plural_supports_locale(const char *tag);

#endif
