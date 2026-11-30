#ifndef TSLLVM_ICU_RELATIVE_LOCALE_H
#define TSLLVM_ICU_RELATIVE_LOCALE_H

#include <stddef.h>
#include <stdint.h>

char *tsllvm_icu_resolve_relative_locale(const char *const *requests,
                                         size_t count, const char *numbering,
                                         char **public_locale);
int32_t tsllvm_icu_relative_supports_locale(const char *tag);

#endif
