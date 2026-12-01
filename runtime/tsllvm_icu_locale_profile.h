#ifndef TSLLVM_ICU_LOCALE_PROFILE_H
#define TSLLVM_ICU_LOCALE_PROFILE_H

#include "tsllvm_intl_lookup.h"
#include <stdint.h>
#include <unicode/uloc.h>

typedef struct {
  const char **locales;
  size_t count;
  bool full;
} tsllvm_icu_locale_profile;

void tsllvm_icu_load_locale_profile(tsllvm_icu_locale_profile *profile,
                                    const unsigned char *data);
const char *tsllvm_icu_host_locale(char tag[ULOC_FULLNAME_CAPACITY]);
const char *tsllvm_icu_profile_default(const tsllvm_icu_locale_profile *profile,
                                       const char *host);
char *tsllvm_icu_resolve_base_locale(const tsllvm_icu_locale_profile *profile,
                                     const char *const *requests,
                                     size_t request_count);
bool tsllvm_icu_valid_numbering_system(const char *name);
char *tsllvm_icu_resolve_numbering_locale(
    const tsllvm_icu_locale_profile *profile, const char *const *requests,
    size_t request_count, const char *numbering_option, char **public_locale);
int32_t tsllvm_icu_profile_supports(const tsllvm_icu_locale_profile *profile,
                                    const char *tag);

#endif
