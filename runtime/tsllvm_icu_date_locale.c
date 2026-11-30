#include "tsllvm_icu_date_locale.h"
#include "tsllvm_icu_date.h"
#include "tsllvm_icu_locale_profile.h"
#include "tsllvm_icu_provider.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/ucal.h>
#include <unicode/uenum.h>

extern const unsigned char tsllvm_icu_date_locale_profile[];
static tsllvm_icu_locale_profile profile;
static pthread_once_t locale_profile_once = PTHREAD_ONCE_INIT;

static void read_locale_profile(void) {
  tsllvm_icu_load_locale_profile(&profile, tsllvm_icu_date_locale_profile);
}

int32_t tsllvm_icu_date_supports_locale(const char *tag) {
  pthread_once(&locale_profile_once, read_locale_profile);
  return tsllvm_icu_profile_supports(&profile, tag);
}

static void calendar_keyword(char locale[ULOC_FULLNAME_CAPACITY],
                             const char *type, UErrorCode *status) {
  if (!*type)
    return;
  const char *legacy = uloc_toLegacyType("calendar", type);
  UErrorCode enumeration_status = U_ZERO_ERROR;
  UEnumeration *values = ucal_getKeywordValuesForLocale(
      "calendar", locale, false, &enumeration_status);
  if (values && legacy) {
    const char *value;
    while ((value = uenum_next(values, NULL, &enumeration_status))) {
      if (strcmp(value, legacy) != 0)
        continue;
      uloc_setKeywordValue("calendar", legacy, locale, ULOC_FULLNAME_CAPACITY,
                           status);
      break;
    }
  }
  uenum_close(values);
}

static void locale_keyword(const tsllvm_intl_locale_match *match,
                           const char *key, char *output, size_t capacity) {
  size_t length;
  const char *value = tsllvm_intl_lookup_keyword(match, key, &length);
  if (value && length < capacity)
    memcpy(output, value, length);
}

char *tsllvm_icu_resolve_date_locale(const char *const *requests,
                                     size_t request_count) {
  if (!tsllvm_icu_init())
    return NULL;
  pthread_once(&locale_profile_once, read_locale_profile);
  tsllvm_intl_locale_match match;
  if (!profile.locales || !profile.count ||
      !tsllvm_intl_lookup(profile.locales, profile.count, requests,
                          request_count, &match))
    return NULL;
  char host[ULOC_FULLNAME_CAPACITY];
  if (!match.locale) {
    tsllvm_icu_host_locale(host);
    match.locale = tsllvm_icu_profile_default(&profile, host);
  }
  if (!match.locale)
    return NULL;
  char locale[ULOC_FULLNAME_CAPACITY];
  UErrorCode status = U_ZERO_ERROR;
  uloc_forLanguageTag(match.locale, locale, sizeof locale, NULL, &status);

  char calendar[ULOC_KEYWORDS_CAPACITY] = {0};
  char numbers[9] = {0};
  char hours[4] = {0};
  locale_keyword(&match, "ca", calendar, sizeof calendar);
  locale_keyword(&match, "nu", numbers, sizeof numbers);
  locale_keyword(&match, "hc", hours, sizeof hours);
  calendar_keyword(locale, calendar, &status);
  if (tsllvm_icu_valid_numbering_system(numbers))
    uloc_setKeywordValue("numbers", numbers, locale, sizeof locale, &status);
  if (strcmp(hours, "h11") == 0 || strcmp(hours, "h12") == 0 ||
      strcmp(hours, "h23") == 0 || strcmp(hours, "h24") == 0)
    uloc_setKeywordValue("hours", hours, locale, sizeof locale, &status);
  if (U_FAILURE(status) || status == U_STRING_NOT_TERMINATED_WARNING ||
      !tsllvm_icu_date_prime_default_zone())
    return NULL;
  size_t size = strlen(locale) + 1;
  char *result = malloc(size);
  if (result)
    memcpy(result, locale, size);
  return result;
}

uint16_t *tsllvm_icu_date_at_locale(const char *locale, double milliseconds,
                                    int32_t *length) {
  return tsllvm_icu_date_method_at_locale(locale, milliseconds, 1, length);
}
