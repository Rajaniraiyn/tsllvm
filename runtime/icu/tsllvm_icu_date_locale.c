#include "tsllvm_icu_date_locale.h"
#include "tsllvm_icu_date.h"
#include "tsllvm_icu_locale_profile.h"
#include "tsllvm_icu_provider.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/ucal.h>
#include <unicode/udatpg.h>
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

static bool calendar_keyword(char locale[ULOC_FULLNAME_CAPACITY],
                             const char *type, UErrorCode *status) {
  if (!*type)
    return false;
  const char *legacy = uloc_toLegacyType("calendar", type);
  UErrorCode enumeration_status = U_ZERO_ERROR;
  UEnumeration *values = ucal_getKeywordValuesForLocale(
      "calendar", locale, false, &enumeration_status);
  bool recognized = false;
  if (values && legacy) {
    const char *value;
    while ((value = uenum_next(values, NULL, &enumeration_status))) {
      if (strcmp(value, legacy) != 0)
        continue;
      uloc_setKeywordValue("calendar", legacy, locale, ULOC_FULLNAME_CAPACITY,
                           status);
      recognized = true;
      break;
    }
  }
  uenum_close(values);
  return recognized;
}

static void locale_keyword(const tsllvm_intl_locale_match *match,
                           const char *key, char *output, size_t capacity) {
  size_t length;
  const char *value = tsllvm_intl_lookup_keyword(match, key, &length);
  if (value && length < capacity)
    memcpy(output, value, length);
}

static char *resolve_date_locale(const char *const *requests,
                                 size_t request_count, const char *calendar_opt,
                                 const char *numbering_opt, int32_t *cycle,
                                 char **public_locale) {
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
  if (U_FAILURE(status) || status == U_STRING_NOT_TERMINATED_WARNING)
    return NULL;
  char visible[ULOC_FULLNAME_CAPACITY];
  if (public_locale)
    memcpy(visible, locale, strlen(locale) + 1);
  if (calendar_opt && calendar_keyword(locale, calendar_opt, &status) &&
      public_locale && strcmp(calendar_opt, calendar) != 0)
    uloc_setKeywordValue("calendar", NULL, visible, sizeof visible, &status);
  if (numbering_opt && tsllvm_icu_valid_numbering_system(numbering_opt)) {
    uloc_setKeywordValue("numbers", numbering_opt, locale, sizeof locale,
                         &status);
    if (public_locale && strcmp(numbering_opt, numbers) != 0)
      uloc_setKeywordValue("numbers", NULL, visible, sizeof visible, &status);
  }
  if (U_FAILURE(status) || status == U_STRING_NOT_TERMINATED_WARNING)
    return NULL;
  if (cycle) {
    UDateTimePatternGenerator *generator = udatpg_open(locale, &status);
    UDateFormatHourCycle defaults =
        udatpg_getDefaultHourCycle(generator, &status);
    udatpg_close(generator);
    if (U_FAILURE(status))
      return NULL;
    static const int32_t hour_cycles[] = {
        [UDAT_HOUR_CYCLE_11] = TSLLVM_DATE_H11,
        [UDAT_HOUR_CYCLE_12] = TSLLVM_DATE_H12,
        [UDAT_HOUR_CYCLE_23] = TSLLVM_DATE_H23,
        [UDAT_HOUR_CYCLE_24] = TSLLVM_DATE_H24};
    int32_t preferred = hour_cycles[defaults];
    if (*cycle == TSLLVM_DATE_USE_HOUR12 || *cycle == TSLLVM_DATE_USE_HOUR24) {
      if (*cycle == TSLLVM_DATE_USE_HOUR12 && preferred > TSLLVM_DATE_H12) {
        char country[ULOC_COUNTRY_CAPACITY];
        uloc_getCountry(locale, country, sizeof country, &status);
        preferred =
            strcmp(country, "JP") == 0 ? TSLLVM_DATE_H11 : TSLLVM_DATE_H12;
      } else if (*cycle == TSLLVM_DATE_USE_HOUR24 &&
                 preferred <= TSLLVM_DATE_H12) {
        preferred = TSLLVM_DATE_H23;
      }
      *cycle = preferred;
    } else if (!*cycle) {
      *cycle = preferred;
    }
  }
  size_t size = strlen(locale) + 1;
  char *result = malloc(size);
  if (!result)
    return NULL;
  memcpy(result, locale, size);
  if (public_locale) {
    size = strlen(visible) + 1;
    *public_locale = malloc(size);
    if (!*public_locale) {
      free(result);
      return NULL;
    }
    memcpy(*public_locale, visible, size);
  }
  return result;
}

char *tsllvm_icu_resolve_date_locale(const char *const *requests,
                                     size_t request_count) {
  return tsllvm_icu_date_prime_default_zone()
             ? resolve_date_locale(requests, request_count, NULL, NULL, NULL,
                                   NULL)
             : NULL;
}

char *tsllvm_icu_configure_date_locale(const char *const *requests,
                                       size_t count, const char *calendar,
                                       const char *numbering_system,
                                       int32_t *hour_cycle,
                                       char **public_locale) {
  return resolve_date_locale(requests, count, calendar, numbering_system,
                             hour_cycle, public_locale);
}

uint16_t *tsllvm_icu_date_at_locale(const char *locale, double milliseconds,
                                    int32_t *length) {
  return tsllvm_icu_date_method_at_locale(locale, milliseconds, 1, length);
}
