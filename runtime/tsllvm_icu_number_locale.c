#include "tsllvm_icu_number_locale.h"
#include "tsllvm_icu_locale_profile.h"
#include "tsllvm_icu_provider.h"
#include "tsllvm_intl_lookup.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/uloc.h>
#include <unicode/unumsys.h>

extern const unsigned char tsllvm_icu_number_locale_profile[];

static tsllvm_icu_locale_profile profile;
static pthread_once_t locale_profile_once = PTHREAD_ONCE_INIT;

static void read_locale_profile(void) {
  tsllvm_icu_load_locale_profile(&profile, tsllvm_icu_number_locale_profile);
}

static void numbering_keyword(const tsllvm_intl_locale_match *match,
                              char number_system[9]) {
  size_t length;
  const char *value = tsllvm_intl_lookup_keyword(match, "nu", &length);
  if (value && length >= 3 && length <= 8 && !memchr(value, '-', length))
    memcpy(number_system, value, length);
}

static int valid_numbering_system(const char *name) {
  if (!*name || strcmp(name, "native") == 0 || strcmp(name, "finance") == 0 ||
      strcmp(name, "traditio") == 0)
    return 0;
  UErrorCode status = U_ZERO_ERROR;
  UNumberingSystem *system = unumsys_openByName(name, &status);
  int valid = U_SUCCESS(status) && system && !unumsys_isAlgorithmic(system);
  unumsys_close(system);
  return valid;
}

static char *with_numbering_system(const char *base,
                                   const char *number_system) {
  int use_extension = valid_numbering_system(number_system);
  size_t size = strlen(base) + 1;
  if (use_extension)
    size += strlen("-u-nu-") + strlen(number_system);
  char *output = malloc(size);
  if (output) {
    if (use_extension)
      snprintf(output, size, "%s-u-nu-%s", base, number_system);
    else
      memcpy(output, base, size);
  }
  return output;
}

static void host_locale(char tag[ULOC_FULLNAME_CAPACITY],
                        char number_system[9]) {
  const char *name = tsllvm_icu_host_locale(tag);
  UErrorCode status = U_ZERO_ERROR;
  int32_t length =
      uloc_getKeywordValue(name, "numbers", number_system, 9, &status);
  if (length == 0 && U_SUCCESS(status))
    uloc_getKeywordValue(name, "nu", number_system, 9, &status);
  if (U_FAILURE(status) || status == U_STRING_NOT_TERMINATED_WARNING)
    number_system[0] = 0;
}

char *tsllvm_icu_resolve_number_locale(const char *const *requests,
                                       size_t request_count) {
  if (!tsllvm_icu_init())
    return NULL;
  pthread_once(&locale_profile_once, read_locale_profile);
  if (!profile.locales || !profile.count)
    return NULL;
  tsllvm_intl_locale_match match;
  if (!tsllvm_intl_lookup(profile.locales, profile.count, requests,
                          request_count, &match))
    return NULL;
  char number_system[9] = {0};
  if (match.locale) {
    numbering_keyword(&match, number_system);
    return with_numbering_system(match.locale, number_system);
  }

  char host[ULOC_FULLNAME_CAPACITY];
  host_locale(host, number_system);
  const char *base = tsllvm_icu_profile_default(&profile, host);
  return base ? with_numbering_system(base, number_system) : NULL;
}
