#ifndef TSLLVM_ICU_COLLATOR_LOCALE_H
#define TSLLVM_ICU_COLLATOR_LOCALE_H

#include <stddef.h>
#include <stdint.h>

// Requests are canonical and deduplicated. Returns an owned ICU locale ID.
char *tsllvm_icu_resolve_collator_locale(const char *const *requests,
                                         size_t request_count);
char *tsllvm_icu_resolve_collator_options(const char *const *requests,
                                          size_t request_count, int32_t flags,
                                          const char *collation,
                                          char **resolved_tag);
int32_t tsllvm_icu_collator_supports_locale(const char *tag);

#endif
