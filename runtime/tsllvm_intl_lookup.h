#ifndef TSLLVM_INTL_LOOKUP_H
#define TSLLVM_INTL_LOOKUP_H

#include <stdbool.h>
#include <stddef.h>

typedef struct {
  const char *locale;    // Borrows from available locales.
  const char *extension; // Borrows from the matched requested tag.
  size_t extension_length;
} tsllvm_intl_locale_match;

// Tags have already been canonicalized. Available locales are sorted by
// byte order. True with match->locale == NULL means no requested tag matched.
bool tsllvm_intl_lookup(const char *const *available, size_t available_count,
                        const char *const *requested, size_t requested_count,
                        tsllvm_intl_locale_match *match);

// NULL means the key is absent. A zero-length slice means a bare key.
const char *tsllvm_intl_lookup_keyword(const tsllvm_intl_locale_match *match,
                                       const char key[2], size_t *length);

#endif
