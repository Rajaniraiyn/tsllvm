#ifndef TSLLVM_ICU_COLLATOR_LOCALE_H
#define TSLLVM_ICU_COLLATOR_LOCALE_H

#include <stddef.h>

// Requests are canonical and deduplicated. Returns an owned ICU locale ID.
char *tsllvm_icu_resolve_collator_locale(const char *const *requests,
                                         size_t request_count);

#endif
