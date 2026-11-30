#include "tsllvm_icu_plural_locale.h"
#include "tsllvm_icu_locale_profile.h"
#include "tsllvm_icu_provider.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

extern const unsigned char tsllvm_icu_plural_locale_profile[];
static tsllvm_icu_locale_profile profile;
static pthread_once_t profile_once = PTHREAD_ONCE_INIT;

static void load_profile(void) {
  tsllvm_icu_load_locale_profile(&profile, tsllvm_icu_plural_locale_profile);
}

int32_t tsllvm_icu_plural_supports_locale(const char *tag) {
  pthread_once(&profile_once, load_profile);
  return tsllvm_icu_profile_supports(&profile, tag);
}

char *tsllvm_icu_resolve_plural_locale(const char *const *requests,
                                       size_t request_count) {
  if (!tsllvm_icu_init())
    return NULL;
  pthread_once(&profile_once, load_profile);
  tsllvm_intl_locale_match match;
  if (!profile.locales || !profile.count ||
      !tsllvm_intl_lookup(profile.locales, profile.count, requests,
                          request_count, &match))
    return NULL;
  const char *tag = match.locale;
  char host[ULOC_FULLNAME_CAPACITY];
  if (!tag) {
    tsllvm_icu_host_locale(host);
    tag = tsllvm_icu_profile_default(&profile, host);
  }
  if (!tag)
    return NULL;
  size_t size = strlen(tag) + 1;
  char *result = malloc(size);
  if (result)
    memcpy(result, tag, size);
  return result;
}
