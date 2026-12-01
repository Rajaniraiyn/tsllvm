#include "tsllvm_icu_locale_info.h"
#include "tsllvm_icu_locale.h"
#include "tsllvm_icu_provider.h"

#include <stdlib.h>
#include <string.h>
#include <unicode/ucal.h>
#include <unicode/ucol.h>
#include <unicode/udatpg.h>
#include <unicode/uenum.h>
#include <unicode/ulocale.h>
#include <unicode/unumsys.h>

static char *copy_value(const char *text) {
  size_t size = strlen(text) + 1;
  char *result = malloc(size);
  if (result)
    memcpy(result, text, size);
  return result;
}

static int32_t singleton(char *value, char ***out) {
  char **values = value ? malloc(sizeof *values) : NULL;
  if (!values) {
    free(value);
    return TSLLVM_LOCALE_VALUES_ERROR;
  }
  values[0] = value;
  *out = values;
  return 1;
}

static int compare_values(const void *left, const void *right) {
  return strcmp(*(const char *const *)left, *(const char *const *)right);
}

static int32_t collect_values(UEnumeration *items, UErrorCode status,
                              const char *key, bool sort, char ***out) {
  int32_t capacity =
      U_SUCCESS(status) && items ? uenum_count(items, &status) : 0;
  char **values =
      capacity > 0 ? calloc((size_t)capacity, sizeof *values) : NULL;
  int32_t count = 0;
  if (U_SUCCESS(status) && items && (values || capacity == 0)) {
    const char *item;
    while ((item = uenum_next(items, NULL, &status)) != NULL) {
      if (key && strcmp(key, "co") == 0 &&
          (strcmp(item, "standard") == 0 || strcmp(item, "search") == 0))
        continue;
      const char *value = key ? uloc_toUnicodeLocaleType(key, item) : item;
      if (count == capacity || !value || !(values[count] = copy_value(value))) {
        status = U_MEMORY_ALLOCATION_ERROR;
        break;
      }
      ++count;
    }
  } else {
    status = U_MEMORY_ALLOCATION_ERROR;
  }
  uenum_close(items);
  if (U_FAILURE(status)) {
    for (int32_t i = 0; i < count; ++i)
      free(values[i]);
    free(values);
    return TSLLVM_LOCALE_VALUES_ERROR;
  }
  if (sort && count > 1)
    qsort(values, (size_t)count, sizeof *values, compare_values);
  *out = values;
  return count;
}

static int32_t locale_hour_cycles(const char *locale, char ***out) {
  static const char *const names[] = {
      [UDAT_HOUR_CYCLE_11] = "h11",
      [UDAT_HOUR_CYCLE_12] = "h12",
      [UDAT_HOUR_CYCLE_23] = "h23",
      [UDAT_HOUR_CYCLE_24] = "h24",
  };
  UErrorCode status = U_ZERO_ERROR;
  UDateTimePatternGenerator *generator = udatpg_open(locale, &status);
  if (U_FAILURE(status) || !generator) {
    udatpg_close(generator);
    return TSLLVM_LOCALE_VALUES_ERROR;
  }
  UDateFormatHourCycle cycle = udatpg_getDefaultHourCycle(generator, &status);
  udatpg_close(generator);
  if (U_FAILURE(status))
    return TSLLVM_LOCALE_VALUES_ERROR;
  return singleton(copy_value(names[cycle]), out);
}

static int32_t locale_numbering_systems(const char *locale, char ***out) {
  UErrorCode status = U_ZERO_ERROR;
  UNumberingSystem *system = unumsys_open(locale, &status);
  const char *name =
      (U_SUCCESS(status) && system && !unumsys_isAlgorithmic(system))
          ? unumsys_getName(system)
          : "latn";
  char *value = copy_value(name);
  unumsys_close(system);
  return singleton(value, out);
}

static int32_t locale_values(const ULocale *locale, int32_t query,
                             char ***out) {
  const char *id = ulocale_getLocaleID(locale);
  UErrorCode status = U_ZERO_ERROR;
  UEnumeration *items;
  switch (query) {
  case TSLLVM_LOCALE_CALENDARS:
    items = ucal_getKeywordValuesForLocale("calendar", id, true, &status);
    return collect_values(items, status, "ca", false, out);
  case TSLLVM_LOCALE_COLLATIONS:
    items = ucol_getKeywordValuesForLocale("collation", id, true, &status);
    return collect_values(items, status, "co", true, out);
  case TSLLVM_LOCALE_HOUR_CYCLES:
    return locale_hour_cycles(id, out);
  case TSLLVM_LOCALE_NUMBERING_SYSTEMS:
    return locale_numbering_systems(id, out);
  case TSLLVM_LOCALE_TIME_ZONES: {
    const char *region = ulocale_getRegion(locale);
    if (!*region)
      return TSLLVM_LOCALE_VALUES_UNDEFINED;
    items = ucal_openTimeZoneIDEnumeration(UCAL_ZONE_TYPE_CANONICAL, region,
                                           NULL, &status);
    return collect_values(items, status, NULL, true, out);
  }
  }
  return TSLLVM_LOCALE_VALUES_ERROR;
}

int32_t tsllvm_icu_locale_values(const uint16_t *tag, uint32_t length,
                                 int32_t query, char ***values) {
  static const enum tsllvm_locale_property preferences[] = {
      [TSLLVM_LOCALE_CALENDARS] = TSLLVM_LOCALE_CALENDAR,
      [TSLLVM_LOCALE_COLLATIONS] = TSLLVM_LOCALE_COLLATION,
      [TSLLVM_LOCALE_HOUR_CYCLES] = TSLLVM_LOCALE_HOUR_CYCLE,
      [TSLLVM_LOCALE_NUMBERING_SYSTEMS] = TSLLVM_LOCALE_NUMBERING_SYSTEM,
  };
  *values = NULL;
  if (!tsllvm_icu_init())
    return TSLLVM_LOCALE_VALUES_ERROR;
  if (query >= TSLLVM_LOCALE_CALENDARS && query < TSLLVM_LOCALE_TIME_ZONES) {
    char *preferred = NULL;
    if (tsllvm_icu_locale_property(tag, length, preferences[query],
                                   &preferred) != TSLLVM_ICU_LOCALE_OK)
      return TSLLVM_LOCALE_VALUES_ERROR;
    if (preferred)
      return singleton(preferred, values);
  }
  char *ascii = malloc((size_t)length + 1);
  if (!ascii)
    return TSLLVM_LOCALE_VALUES_ERROR;
  for (uint32_t i = 0; i < length; ++i)
    ascii[i] = (char)tag[i];
  ascii[length] = 0;
  UErrorCode status = U_ZERO_ERROR;
  ULocale *locale = ulocale_openForLanguageTag(ascii, -1, &status);
  free(ascii);
  int32_t count = U_SUCCESS(status) && locale
                      ? locale_values(locale, query, values)
                      : TSLLVM_LOCALE_VALUES_ERROR;
  ulocale_close(locale);
  return count;
}
