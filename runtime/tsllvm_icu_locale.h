#ifndef TSLLVM_ICU_LOCALE_H
#define TSLLVM_ICU_LOCALE_H

#include <stdint.h>

enum tsllvm_icu_locale_status {
  TSLLVM_ICU_LOCALE_OK,
  TSLLVM_ICU_LOCALE_INVALID,
  TSLLVM_ICU_LOCALE_ERROR,
};

// On success, out is an owned, nul-terminated canonical BCP 47 tag.
enum tsllvm_icu_locale_status
tsllvm_icu_locale_canonicalize(const uint16_t *input, uint32_t length,
                               char **out);

#endif
