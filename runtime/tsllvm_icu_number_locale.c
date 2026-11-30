#include "tsllvm_icu_number_locale.h"
#include "tsllvm_icu_provider.h"
#include "tsllvm_intl_lookup.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/uloc.h>
#include <unicode/unumsys.h>

extern const unsigned char tsllvm_icu_number_locale_profile[];

static const char **available;
static size_t available_count;
static pthread_once_t locale_profile_once = PTHREAD_ONCE_INIT;

static void read_locale_profile(void) {
  const char *start = (const char *)tsllvm_icu_number_locale_profile + 1;
  for (const char *tag = start; *tag; tag += strlen(tag) + 1)
    ++available_count;
  available = malloc(available_count * sizeof(*available));
  if (!available)
    return;
  for (size_t i = 0; i < available_count; ++i) {
    available[i] = start;
    start += strlen(start) + 1;
  }
}

static size_t subtag_length(const char *start, const char *end) {
  const char *dash = memchr(start, '-', (size_t)(end - start));
  return (size_t)((dash ? dash : end) - start);
}

static void numbering_keyword(const tsllvm_intl_locale_match *match,
                              char number_system[9]) {
  if (!match->extension)
    return;
  const char *end = match->extension + match->extension_length;
  const char *tag = match->extension + 3;
  while (tag < end) {
    size_t length = subtag_length(tag, end);
    if (length == 2 && tag[0] == 'n' && tag[1] == 'u') {
      if (tag + length == end)
        return;
      const char *value = tag + length + 1;
      length = subtag_length(value, end);
      if (length < 3 || length > 8)
        return;
      if (value + length < end && subtag_length(value + length + 1, end) != 2)
        return;
      memcpy(number_system, value, length);
      number_system[length] = 0;
      return;
    }
    if (tag + length == end)
      return;
    tag += length + 1;
  }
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
  const char *name = uloc_getDefault();
  if (strcmp(name, "en_US_POSIX") == 0 || strcmp(name, "c") == 0) {
    strcpy(tag, "en-US");
    return;
  }
  UErrorCode status = U_ZERO_ERROR;
  char base[ULOC_FULLNAME_CAPACITY];
  uloc_getBaseName(name, base, sizeof base, &status);
  uloc_toLanguageTag(base, tag, ULOC_FULLNAME_CAPACITY, false, &status);
  if (U_FAILURE(status))
    strcpy(tag, "und");
  status = U_ZERO_ERROR;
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
  if (!available || !available_count)
    return NULL;
  tsllvm_intl_locale_match match;
  if (!tsllvm_intl_lookup(available, available_count, requests, request_count,
                          &match))
    return NULL;
  char number_system[9] = {0};
  if (match.locale) {
    numbering_keyword(&match, number_system);
    return with_numbering_system(match.locale, number_system);
  }

  char host[ULOC_FULLNAME_CAPACITY];
  host_locale(host, number_system);
  if (tsllvm_icu_number_locale_profile[0])
    return with_numbering_system(host, number_system);

  const char *defaults[] = {host, "en-US"};
  if (!tsllvm_intl_lookup(available, available_count, defaults, 2, &match))
    return NULL;
  const char *base = match.locale ? match.locale : available[0];
  return with_numbering_system(base, number_system);
}
