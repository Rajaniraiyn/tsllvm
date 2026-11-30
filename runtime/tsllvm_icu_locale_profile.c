#include "tsllvm_icu_locale_profile.h"

#include <stdlib.h>
#include <string.h>
#include <unicode/unumsys.h>

void tsllvm_icu_load_locale_profile(tsllvm_icu_locale_profile *profile,
                                    const unsigned char *data) {
  const char *start = (const char *)data + 1;
  profile->full = data[0] != 0;
  for (const char *tag = start; *tag; tag += strlen(tag) + 1)
    ++profile->count;
  profile->locales = malloc(profile->count * sizeof(*profile->locales));
  if (!profile->locales)
    return;
  for (size_t i = 0; i < profile->count; ++i) {
    profile->locales[i] = start;
    start += strlen(start) + 1;
  }
}

const char *tsllvm_icu_host_locale(char tag[ULOC_FULLNAME_CAPACITY]) {
  const char *locale = uloc_getDefault();
  if (strcmp(locale, "en_US_POSIX") == 0 || strcmp(locale, "c") == 0) {
    strcpy(tag, "en-US");
    return "en_US";
  }
  UErrorCode status = U_ZERO_ERROR;
  char base[ULOC_FULLNAME_CAPACITY];
  uloc_getBaseName(locale, base, sizeof base, &status);
  uloc_toLanguageTag(base, tag, ULOC_FULLNAME_CAPACITY, false, &status);
  if (U_FAILURE(status))
    strcpy(tag, "und");
  return locale;
}

const char *tsllvm_icu_profile_default(const tsllvm_icu_locale_profile *profile,
                                       const char *host) {
  if (profile->full)
    return host;
  tsllvm_intl_locale_match match;
  const char *defaults[] = {host, "en-US"};
  if (!tsllvm_intl_lookup(profile->locales, profile->count, defaults, 2,
                          &match))
    return NULL;
  return match.locale ? match.locale : profile->locales[0];
}

bool tsllvm_icu_valid_numbering_system(const char *name) {
  if (!*name || strcmp(name, "native") == 0 || strcmp(name, "finance") == 0 ||
      strcmp(name, "traditio") == 0)
    return false;
  UErrorCode status = U_ZERO_ERROR;
  UNumberingSystem *system = unumsys_openByName(name, &status);
  bool valid = U_SUCCESS(status) && system && !unumsys_isAlgorithmic(system);
  unumsys_close(system);
  return valid;
}

int32_t tsllvm_icu_profile_supports(const tsllvm_icu_locale_profile *profile,
                                    const char *tag) {
  tsllvm_intl_locale_match match;
  if (!profile->locales || !profile->count ||
      !tsllvm_intl_lookup(profile->locales, profile->count, &tag, 1, &match))
    return -1;
  return match.locale != NULL;
}
