#include "tsllvm_icu_list_locale.h"
#include "tsllvm_icu_locale_profile.h"
#include "tsllvm_icu_provider.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

extern const unsigned char tsllvm_icu_list_locale_profile[];

static tsllvm_icu_locale_profile profile;
static pthread_once_t profile_once = PTHREAD_ONCE_INIT;

static void load_profile(void) {
  tsllvm_icu_load_locale_profile(&profile, tsllvm_icu_list_locale_profile);
}

int32_t tsllvm_icu_list_supports_locale(const char *tag) {
  pthread_once(&profile_once, load_profile);
  return tsllvm_icu_profile_supports(&profile, tag);
}

char *tsllvm_icu_resolve_list_locale(const char *const *requests,
                                     size_t count) {
  if (!tsllvm_icu_init())
    return NULL;
  pthread_once(&profile_once, load_profile);
  tsllvm_intl_locale_match match;
  if (!profile.locales || !profile.count ||
      !tsllvm_intl_lookup(profile.locales, profile.count, requests, count,
                          &match))
    return NULL;
  char host[ULOC_FULLNAME_CAPACITY];
  if (!match.locale) {
    tsllvm_icu_host_locale(host);
    match.locale = tsllvm_icu_profile_default(&profile, host);
  }
  if (!match.locale)
    return NULL;
  size_t size = strlen(match.locale) + 1;
  char *result = malloc(size);
  if (result)
    memcpy(result, match.locale, size);
  return result;
}
