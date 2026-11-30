#include "tsllvm_icu_number_locale.h"
#include "tsllvm_icu_locale_profile.h"
#include "tsllvm_icu_provider.h"

#include <pthread.h>
#include <string.h>
#include <unicode/ucurr.h>
#include <unicode/unumsys.h>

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
  return tsllvm_icu_configure_number_locale(requests, request_count, NULL,
                                            NULL);
}

char *tsllvm_icu_configure_number_locale(const char *const *requests,
                                         size_t request_count,
                                         const char *numbering_system,
                                         char **public_locale) {
  if (!tsllvm_icu_init())
    return NULL;
  pthread_once(&locale_profile_once, read_locale_profile);
  return tsllvm_icu_resolve_numbering_locale(&profile, requests, request_count,
                                             numbering_system, public_locale);
}

int32_t tsllvm_icu_currency_digits(const uint16_t *currency) {
  UErrorCode status = U_ZERO_ERROR;
  int32_t digits = ucurr_getDefaultFractionDigits(currency, &status);
  return U_SUCCESS(status) ? digits : 2;
}

int32_t tsllvm_icu_numbering_system(const char *locale, char out[9]) {
  if (!tsllvm_icu_init())
    return 0;
  UErrorCode status = U_ZERO_ERROR;
  UNumberingSystem *system = unumsys_open(locale, &status);
  int32_t length = 0;
  if (U_SUCCESS(status) && system) {
    const char *name = unumsys_getName(system);
    size_t size = strlen(name);
    if (size < 9) {
      memcpy(out, name, size + 1);
      length = (int32_t)size;
    }
  }
  unumsys_close(system);
  return length;
}
