#include "tsllvm_icu_relative_locale.h"
#include "tsllvm_icu_locale_profile.h"
#include "tsllvm_icu_provider.h"

#include <pthread.h>

// Node exposes DateTimeFormat's available locales for RelativeTimeFormat.
extern const unsigned char tsllvm_icu_date_locale_profile[];

static tsllvm_icu_locale_profile profile;
static pthread_once_t profile_once = PTHREAD_ONCE_INIT;

static void load_profile(void) {
  tsllvm_icu_load_locale_profile(&profile, tsllvm_icu_date_locale_profile);
}

int32_t tsllvm_icu_relative_supports_locale(const char *tag) {
  pthread_once(&profile_once, load_profile);
  return tsllvm_icu_profile_supports(&profile, tag);
}

char *tsllvm_icu_resolve_relative_locale(const char *const *requests,
                                         size_t count, const char *numbering,
                                         char **public_locale) {
  if (!tsllvm_icu_init())
    return NULL;
  pthread_once(&profile_once, load_profile);
  return tsllvm_icu_resolve_numbering_locale(&profile, requests, count,
                                             numbering, public_locale);
}
