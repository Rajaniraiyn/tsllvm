#include "tsllvm_icu_number_locale.h"
#include "tsllvm_icu_locale_profile.h"
#include "tsllvm_icu_provider.h"

#include <pthread.h>

extern const unsigned char tsllvm_icu_number_locale_profile[];

static tsllvm_icu_locale_profile profile;
static pthread_once_t locale_profile_once = PTHREAD_ONCE_INIT;

static void read_locale_profile(void) {
  tsllvm_icu_load_locale_profile(&profile, tsllvm_icu_number_locale_profile);
}

int32_t tsllvm_icu_number_supports_locale(const char *tag) {
  pthread_once(&locale_profile_once, read_locale_profile);
  return tsllvm_icu_profile_supports(&profile, tag);
}

char *tsllvm_icu_resolve_number_locale(const char *const *requests,
                                       size_t request_count) {
  if (!tsllvm_icu_init())
    return NULL;
  pthread_once(&locale_profile_once, read_locale_profile);
  return tsllvm_icu_resolve_numbering_locale(&profile, requests, request_count,
                                             NULL, NULL);
}
