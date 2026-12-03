#include "tsllvm_icu_collator_locale.h"
#include "tsllvm_icu_collator.h"
#include "tsllvm_icu_locale_profile.h"
#include "tsllvm_icu_provider.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

extern const unsigned char tsllvm_icu_collator_locale_profile[];
static tsllvm_icu_locale_profile profile;
static pthread_once_t locale_profile_once = PTHREAD_ONCE_INIT;

static void read_locale_profile(void) {
  tsllvm_icu_load_locale_profile(&profile, tsllvm_icu_collator_locale_profile);
}

int32_t tsllvm_icu_collator_supports_locale(const char *tag) {
  pthread_once(&locale_profile_once, read_locale_profile);
  return tsllvm_icu_profile_supports(&profile, tag);
}

static bool same_value(const char *value, size_t length, const char *expected) {
  return value && strlen(expected) == length &&
         memcmp(value, expected, length) == 0;
}

static void apply_keywords(const tsllvm_intl_locale_match *match, char *locale,
                           UErrorCode *status) {
  size_t length;
  const char *value = tsllvm_intl_lookup_keyword(match, "co", &length);
  char type[64];
  if (value && length && length < sizeof type) {
    memcpy(type, value, length);
    type[length] = 0;
    const char *tailoring = tsllvm_icu_collator_tailoring(locale, type);
    if (tailoring)
      uloc_setKeywordValue("collation", tailoring, locale,
                           ULOC_FULLNAME_CAPACITY, status);
  }

  value = tsllvm_intl_lookup_keyword(match, "kn", &length);
  if (value && (length == 0 || same_value(value, length, "true")))
    uloc_setKeywordValue("colnumeric", "yes", locale, ULOC_FULLNAME_CAPACITY,
                         status);
  else if (same_value(value, length, "false"))
    uloc_setKeywordValue("colnumeric", "no", locale, ULOC_FULLNAME_CAPACITY,
                         status);

  value = tsllvm_intl_lookup_keyword(match, "kf", &length);
  const char *case_first = same_value(value, length, "upper")   ? "upper"
                           : same_value(value, length, "lower") ? "lower"
                           : same_value(value, length, "false") ? "no"
                                                                : NULL;
  if (case_first)
    uloc_setKeywordValue("colcasefirst", case_first, locale,
                         ULOC_FULLNAME_CAPACITY, status);
}

static void apply_options(char *locale, int32_t capacity, int32_t flags,
                          const char *collation, UErrorCode *status) {
  bool search = (flags & TSLLVM_ICU_COLLATOR_SEARCH) != 0;
  const char *tailoring =
      search ? "search" : tsllvm_icu_collator_tailoring(locale, collation);
  if (tailoring)
    uloc_setKeywordValue("collation", tailoring, locale, capacity, status);

  static const char *const strengths[] = {NULL, "primary", "secondary",
                                          "primary", "tertiary"};
  int32_t sensitivity = flags & 7;
  if (!search && sensitivity == TSLLVM_ICU_SENSITIVITY_DEFAULT)
    sensitivity = TSLLVM_ICU_SENSITIVITY_VARIANT;
  if (sensitivity && sensitivity <= TSLLVM_ICU_SENSITIVITY_VARIANT)
    uloc_setKeywordValue("colstrength", strengths[sensitivity], locale,
                         capacity, status);
  if (sensitivity == TSLLVM_ICU_SENSITIVITY_CASE)
    uloc_setKeywordValue("colcaselevel", "yes", locale, capacity, status);

  static const char *const case_first[] = {NULL, "no", "upper", "lower"};
  int32_t first = (flags >> 3) & 3;
  if (first)
    uloc_setKeywordValue("colcasefirst", case_first[first], locale, capacity,
                         status);
  int32_t numeric = (flags >> 5) & 3;
  if (numeric)
    uloc_setKeywordValue("colnumeric",
                         numeric == TSLLVM_ICU_SWITCH_ON ? "yes" : "no", locale,
                         capacity, status);
  int32_t punctuation = (flags >> 7) & 3;
  if (punctuation)
    uloc_setKeywordValue("colalternate",
                         punctuation == TSLLVM_ICU_SWITCH_ON ? "shifted"
                                                             : "non-ignorable",
                         locale, capacity, status);
}

static char *resolved_collator_tag(const char *icu_locale, int32_t flags,
                                   const char *collation) {
  char locale[ULOC_FULLNAME_CAPACITY * 2];
  size_t length = strlen(icu_locale);
  if (length >= sizeof locale)
    return NULL;
  memcpy(locale, icu_locale, length + 1);
  UErrorCode status = U_ZERO_ERROR;
  const char *tailoring = tsllvm_icu_collator_tailoring(locale, collation);
  char keyword[32];
  if (tailoring) {
    int32_t length = uloc_getKeywordValue(locale, "collation", keyword,
                                          sizeof keyword, &status);
    if (length > 0 && U_SUCCESS(status)) {
      const char *unicode = uloc_toUnicodeLocaleType("co", keyword);
      if (unicode && strcmp(unicode, collation) != 0)
        uloc_setKeywordValue("collation", NULL, locale, sizeof locale, &status);
    } else if (!(flags & TSLLVM_ICU_COLLATOR_SEARCH)) {
      uloc_setKeywordValue("collation", tailoring, locale, sizeof locale,
                           &status);
    }
  }
  int32_t numeric = (flags >> 5) & 3;
  if (numeric &&
      uloc_getKeywordValue(locale, "colnumeric", keyword, sizeof keyword,
                           &status) > 0 &&
      U_SUCCESS(status) &&
      ((numeric == TSLLVM_ICU_SWITCH_ON) != (strcmp(keyword, "yes") == 0)))
    uloc_setKeywordValue("colnumeric", NULL, locale, sizeof locale, &status);

  int32_t first = (flags >> 3) & 3;
  static const char *const case_first[] = {NULL, "no", "upper", "lower"};
  if (first &&
      uloc_getKeywordValue(locale, "colcasefirst", keyword, sizeof keyword,
                           &status) > 0 &&
      U_SUCCESS(status) && strcmp(keyword, case_first[first]) != 0)
    uloc_setKeywordValue("colcasefirst", NULL, locale, sizeof locale, &status);

  char tag[ULOC_FULLNAME_CAPACITY * 2];
  int32_t size = uloc_toLanguageTag(locale, tag, sizeof tag, false, &status);
  if (U_FAILURE(status) || status == U_STRING_NOT_TERMINATED_WARNING ||
      size <= 0)
    return NULL;
  char *result = malloc((size_t)size + 1);
  if (result)
    memcpy(result, tag, (size_t)size + 1);
  return result;
}

char *tsllvm_icu_resolve_collator_options(const char *const *requests,
                                          size_t request_count, int32_t flags,
                                          const char *collation,
                                          char **resolved_tag) {
  if (resolved_tag)
    *resolved_tag = NULL;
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
  char locale[ULOC_FULLNAME_CAPACITY * 2];
  UErrorCode status = U_ZERO_ERROR;
  uloc_forLanguageTag(match.locale, locale, sizeof locale, NULL, &status);
  apply_keywords(&match, locale, &status);
  if (U_FAILURE(status) || status == U_STRING_NOT_TERMINATED_WARNING)
    return NULL;
  char *tag =
      resolved_tag ? resolved_collator_tag(locale, flags, collation) : NULL;
  if (resolved_tag && !tag)
    return NULL;
  apply_options(locale, sizeof locale, flags, collation, &status);
  if (U_FAILURE(status) || status == U_STRING_NOT_TERMINATED_WARNING) {
    free(tag);
    return NULL;
  }
  size_t size = strlen(locale) + 1;
  char *result = malloc(size);
  if (!result) {
    free(tag);
    return NULL;
  }
  memcpy(result, locale, size);
  if (resolved_tag)
    *resolved_tag = tag;
  return result;
}

char *tsllvm_icu_resolve_collator_locale(const char *const *requests,
                                         size_t request_count) {
  return tsllvm_icu_resolve_collator_options(requests, request_count, 0, NULL,
                                             NULL);
}
