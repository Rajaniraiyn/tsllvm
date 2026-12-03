#include "tsllvm_icu_locale_profile.h"

#include <stdio.h>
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
    memcpy(tag, "en-US", sizeof "en-US");
    return "en_US";
  }
  UErrorCode status = U_ZERO_ERROR;
  char base[ULOC_FULLNAME_CAPACITY];
  uloc_getBaseName(locale, base, sizeof base, &status);
  uloc_toLanguageTag(base, tag, ULOC_FULLNAME_CAPACITY, false, &status);
  if (U_FAILURE(status))
    memcpy(tag, "und", sizeof "und");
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

char *tsllvm_icu_resolve_base_locale(const tsllvm_icu_locale_profile *profile,
                                     const char *const *requests,
                                     size_t request_count) {
  tsllvm_intl_locale_match match;
  if (!profile->locales || !profile->count ||
      !tsllvm_intl_lookup(profile->locales, profile->count, requests,
                          request_count, &match))
    return NULL;
  const char *tag = match.locale;
  char host[ULOC_FULLNAME_CAPACITY];
  if (!tag) {
    tsllvm_icu_host_locale(host);
    tag = tsllvm_icu_profile_default(profile, host);
  }
  if (!tag)
    return NULL;
  size_t size = strlen(tag) + 1;
  char *result = malloc(size);
  if (result)
    memcpy(result, tag, size);
  return result;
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

static void host_numbering_system(const char *locale, char system[9]) {
  UErrorCode status = U_ZERO_ERROR;
  int32_t length = uloc_getKeywordValue(locale, "numbers", system, 9, &status);
  if (length == 0 && U_SUCCESS(status))
    uloc_getKeywordValue(locale, "nu", system, 9, &status);
  if (U_FAILURE(status) || status == U_STRING_NOT_TERMINATED_WARNING)
    system[0] = 0;
}

static char *locale_with_numbering(const char *base, const char *system) {
  size_t size = strlen(base) + 1;
  if (system)
    size += strlen("-u-nu-") + strlen(system);
  char *result = malloc(size);
  if (result) {
    if (system)
      snprintf(result, size, "%s-u-nu-%s", base, system);
    else
      memcpy(result, base, size);
  }
  return result;
}

char *tsllvm_icu_resolve_numbering_locale(
    const tsllvm_icu_locale_profile *profile, const char *const *requests,
    size_t request_count, const char *numbering_option, char **public_locale) {
  tsllvm_intl_locale_match match;
  if (!profile->locales || !profile->count ||
      !tsllvm_intl_lookup(profile->locales, profile->count, requests,
                          request_count, &match))
    return NULL;
  char requested[9] = {0};
  char host[ULOC_FULLNAME_CAPACITY];
  const char *base = match.locale;
  if (base) {
    size_t length;
    const char *value = tsllvm_intl_lookup_keyword(&match, "nu", &length);
    if (value && length >= 3 && length <= 8 && !memchr(value, '-', length))
      memcpy(requested, value, length);
  } else {
    const char *locale = tsllvm_icu_host_locale(host);
    host_numbering_system(locale, requested);
    base = tsllvm_icu_profile_default(profile, host);
  }
  if (!base)
    return NULL;
  const char *extension =
      tsllvm_icu_valid_numbering_system(requested) ? requested : NULL;
  bool override =
      numbering_option && tsllvm_icu_valid_numbering_system(numbering_option);
  char *result =
      locale_with_numbering(base, override ? numbering_option : extension);
  if (result && public_locale) {
    if (override && strcmp(requested, numbering_option) != 0)
      extension = NULL;
    *public_locale = locale_with_numbering(base, extension);
    if (!*public_locale) {
      free(result);
      return NULL;
    }
  }
  return result;
}

int32_t tsllvm_icu_profile_supports(const tsllvm_icu_locale_profile *profile,
                                    const char *tag) {
  tsllvm_intl_locale_match match;
  if (!profile->locales || !profile->count ||
      !tsllvm_intl_lookup(profile->locales, profile->count, &tag, 1, &match))
    return -1;
  return match.locale != NULL;
}
