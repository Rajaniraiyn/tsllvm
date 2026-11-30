#ifndef TSLLVM_ICU_LOCALE_H
#define TSLLVM_ICU_LOCALE_H

#include <stdint.h>

enum tsllvm_icu_locale_status {
  TSLLVM_ICU_LOCALE_OK,
  TSLLVM_ICU_LOCALE_INVALID,
  TSLLVM_ICU_LOCALE_ERROR,
};

enum tsllvm_locale_property {
  TSLLVM_LOCALE_BASE_NAME,
  TSLLVM_LOCALE_LANGUAGE,
  TSLLVM_LOCALE_SCRIPT,
  TSLLVM_LOCALE_REGION,
  TSLLVM_LOCALE_CALENDAR,
  TSLLVM_LOCALE_CASE_FIRST,
  TSLLVM_LOCALE_COLLATION,
  TSLLVM_LOCALE_FIRST_DAY,
  TSLLVM_LOCALE_HOUR_CYCLE,
  TSLLVM_LOCALE_NUMERIC,
  TSLLVM_LOCALE_NUMBERING_SYSTEM,
};

// On success, out is an owned, nul-terminated canonical BCP 47 tag.
enum tsllvm_icu_locale_status
tsllvm_icu_locale_canonicalize(const uint16_t *input, uint32_t length,
                               char **out);

// Success returns an owned string, or NULL for an absent property.
enum tsllvm_icu_locale_status tsllvm_icu_locale_property(const uint16_t *input,
                                                         uint32_t length,
                                                         int32_t property,
                                                         char **out);

// Input is a canonical language tag. Returns an owned transformed tag.
char *tsllvm_icu_locale_transform(const char *tag, int32_t maximize);

#endif
