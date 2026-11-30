#ifndef TSLLVM_ICU_NUMBER_LOCALE_H
#define TSLLVM_ICU_NUMBER_LOCALE_H

#include <stddef.h>

// The request list is already canonical and deduplicated. Returns an owned
// language tag containing only the selected numbering-system extension.
char *tsllvm_icu_resolve_number_locale(const char *const *requests,
                                       size_t request_count);

#endif
