#include "tsllvm_icu_locale.h"
#include "tsllvm_icu_provider.h"
#include "tsllvm_intl_locale_tag.h"

#include <stdlib.h>
#include <string.h>
#include <unicode/uloc.h>
#include <unicode/ulocale.h>
#include <unicode/ulocbuilder.h>
#include <unicode/uvernum.h>

// ICU 78.3's C ULocale wraps the same object V8 canonicalizes. The provider
// pins both the ICU source and the Linux x86-64 Itanium C++ ABI. The method
// returns void and takes this and an error reference in ordinary pointer slots.
// Keep this binding in the provider instead of exposing it in tsllvm's ABI.
#if !defined(__linux__) || !defined(__x86_64__) ||                             \
    U_ICU_VERSION_MAJOR_NUM != 78 || U_ICU_VERSION_MINOR_NUM != 3
#error "Locale canonicalization requires the pinned Linux x86-64 ICU provider"
#endif
extern void pinned_locale_canonicalize(ULocale *, UErrorCode *) __asm__(
    "_ZN6icu_786Locale12canonicalizeER10UErrorCode");

static enum tsllvm_icu_locale_status tag_error(UErrorCode status) {
  return status == U_ILLEGAL_ARGUMENT_ERROR ? TSLLVM_ICU_LOCALE_INVALID
                                            : TSLLVM_ICU_LOCALE_ERROR;
}

static enum tsllvm_icu_locale_status
open_locale(const uint16_t *input, uint32_t length, ULocale **out) {
  *out = NULL;
  if (length > INT32_MAX || !tsllvm_intl_is_locale_tag(input, length))
    return TSLLVM_ICU_LOCALE_INVALID;
  if (!tsllvm_icu_init())
    return TSLLVM_ICU_LOCALE_ERROR;
  char *ascii = malloc((size_t)length + 1);
  if (!ascii)
    return TSLLVM_ICU_LOCALE_ERROR;
  for (uint32_t i = 0; i < length; ++i) {
    uint16_t ch = input[i];
    ascii[i] = (char)(ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch);
  }
  ascii[length] = '\0';

  UErrorCode status = U_ZERO_ERROR;
  ULocale *parsed = ulocale_openForLanguageTag(ascii, (int32_t)length, &status);
  free(ascii);
  if (U_FAILURE(status) || !parsed) {
    ulocale_close(parsed);
    return tag_error(status);
  }
  ULocaleBuilder *builder = ulocbld_open();
  if (!builder) {
    ulocale_close(parsed);
    return TSLLVM_ICU_LOCALE_ERROR;
  }
  ulocbld_adoptULocale(builder, parsed);
  ULocale *verified = ulocbld_buildULocale(builder, &status);
  ulocbld_close(builder);
  if (U_SUCCESS(status) && verified)
    pinned_locale_canonicalize(verified, &status);
  if (U_FAILURE(status) || !verified || ulocale_isBogus(verified)) {
    ulocale_close(verified);
    return tag_error(status);
  }
  *out = verified;
  return TSLLVM_ICU_LOCALE_OK;
}

static enum tsllvm_icu_locale_status to_language_tag(const char *name,
                                                     char **out) {
  UErrorCode status = U_ZERO_ERROR;
  int32_t needed = uloc_toLanguageTag(name, NULL, 0, false, &status);
  if (status != U_BUFFER_OVERFLOW_ERROR || needed <= 0 || needed == INT32_MAX)
    return tag_error(status);
  char *tag = malloc((size_t)needed + 1);
  if (!tag)
    return TSLLVM_ICU_LOCALE_ERROR;
  status = U_ZERO_ERROR;
  uloc_toLanguageTag(name, tag, needed + 1, false, &status);
  if (U_FAILURE(status)) {
    free(tag);
    return tag_error(status);
  }
  *out = tag;
  return TSLLVM_ICU_LOCALE_OK;
}

enum tsllvm_icu_locale_status
tsllvm_icu_locale_canonicalize(const uint16_t *input, uint32_t length,
                               char **out) {
  *out = NULL;
  ULocale *locale;
  enum tsllvm_icu_locale_status status = open_locale(input, length, &locale);
  if (status != TSLLVM_ICU_LOCALE_OK)
    return status;
  status = to_language_tag(ulocale_getLocaleID(locale), out);
  ulocale_close(locale);
  return status;
}

static enum tsllvm_icu_locale_status copy_property(const char *text,
                                                   char **out) {
  size_t size = strlen(text) + 1;
  *out = malloc(size);
  if (!*out)
    return TSLLVM_ICU_LOCALE_ERROR;
  memcpy(*out, text, size);
  return TSLLVM_ICU_LOCALE_OK;
}

static enum tsllvm_icu_locale_status
keyword_property(ULocale *locale, const char *key, char **out) {
  UErrorCode status = U_ZERO_ERROR;
  char local[32];
  int32_t length = ulocale_getUnicodeKeywordValue(locale, key, 2, local,
                                                  sizeof local, &status);
  if (status == U_ILLEGAL_ARGUMENT_ERROR || (U_SUCCESS(status) && length == 0))
    return TSLLVM_ICU_LOCALE_OK;
  if (U_SUCCESS(status) && length < (int32_t)sizeof local) {
    const char *value =
        strcmp(local, "yes") == 0 && strcmp(key, "kn") != 0 ? "true" : local;
    if (strcmp(key, "kf") == 0 && strcmp(value, "true") == 0)
      value = "";
    return copy_property(value, out);
  }
  if ((status != U_BUFFER_OVERFLOW_ERROR &&
       status != U_STRING_NOT_TERMINATED_WARNING) ||
      length == INT32_MAX)
    return TSLLVM_ICU_LOCALE_ERROR;
  char *value = malloc((size_t)length + 1);
  if (!value)
    return TSLLVM_ICU_LOCALE_ERROR;
  status = U_ZERO_ERROR;
  ulocale_getUnicodeKeywordValue(locale, key, 2, value, length + 1, &status);
  if (U_FAILURE(status)) {
    free(value);
    return TSLLVM_ICU_LOCALE_ERROR;
  }
  *out = value;
  return TSLLVM_ICU_LOCALE_OK;
}

static enum tsllvm_icu_locale_status
inspect_locale(ULocale *locale, int32_t property, char **out) {
  static const char *const keys[] = {
      [TSLLVM_LOCALE_CALENDAR] = "ca",
      [TSLLVM_LOCALE_CASE_FIRST] = "kf",
      [TSLLVM_LOCALE_COLLATION] = "co",
      [TSLLVM_LOCALE_FIRST_DAY] = "fw",
      [TSLLVM_LOCALE_HOUR_CYCLE] = "hc",
      [TSLLVM_LOCALE_NUMERIC] = "kn",
      [TSLLVM_LOCALE_NUMBERING_SYSTEM] = "nu",
  };
  switch (property) {
  case TSLLVM_LOCALE_BASE_NAME:
    return to_language_tag(ulocale_getBaseName(locale), out);
  case TSLLVM_LOCALE_LANGUAGE: {
    const char *language = ulocale_getLanguage(locale);
    return copy_property(*language ? language : "und", out);
  }
  case TSLLVM_LOCALE_SCRIPT:
  case TSLLVM_LOCALE_REGION: {
    const char *value = property == TSLLVM_LOCALE_SCRIPT
                            ? ulocale_getScript(locale)
                            : ulocale_getRegion(locale);
    return *value ? copy_property(value, out) : TSLLVM_ICU_LOCALE_OK;
  }
  default:
    return property >= TSLLVM_LOCALE_CALENDAR &&
                   (size_t)property < sizeof keys / sizeof *keys
               ? keyword_property(locale, keys[property], out)
               : TSLLVM_ICU_LOCALE_ERROR;
  }
}

enum tsllvm_icu_locale_status tsllvm_icu_locale_property(const uint16_t *input,
                                                         uint32_t length,
                                                         int32_t property,
                                                         char **out) {
  *out = NULL;
  ULocale *locale;
  enum tsllvm_icu_locale_status status = open_locale(input, length, &locale);
  if (status != TSLLVM_ICU_LOCALE_OK)
    return status;
  status = inspect_locale(locale, property, out);
  ulocale_close(locale);
  return status;
}
static ULocale *with_locale_base(const ULocale *source, const char *base,
                                 UErrorCode *status) {
  ULocale *fields = ulocale_openForLocaleID(base, -1, status);
  ULocaleBuilder *builder = ulocbld_open();
  ULocale *result = NULL;
  if (!builder)
    *status = U_MEMORY_ALLOCATION_ERROR;
  if (U_SUCCESS(*status) && fields && builder) {
    ulocbld_setLocale(builder, ulocale_getLocaleID(source), -1);
    ulocbld_setLanguage(builder, ulocale_getLanguage(fields), -1);
    ulocbld_setScript(builder, ulocale_getScript(fields), -1);
    ulocbld_setRegion(builder, ulocale_getRegion(fields), -1);
    ulocbld_setVariant(builder, ulocale_getVariant(fields), -1);
    result = ulocbld_buildULocale(builder, status);
  }
  ulocbld_close(builder);
  ulocale_close(fields);
  return result;
}

char *tsllvm_icu_locale_transform(const char *tag, int32_t maximize) {
  if (!tsllvm_icu_init())
    return NULL;
  UErrorCode status = U_ZERO_ERROR;
  ULocale *source = ulocale_openForLanguageTag(tag, -1, &status);
  if (U_FAILURE(status) || !source) {
    ulocale_close(source);
    return NULL;
  }
  const char *base = ulocale_getBaseName(source);
  const char *name = ulocale_getLocaleID(source);
  int32_t (*transform)(const char *, char *, int32_t, UErrorCode *) =
      maximize ? uloc_addLikelySubtags : uloc_minimizeSubtags;
  char buffer[ULOC_FULLNAME_CAPACITY];
  int32_t length = transform(base, buffer, sizeof buffer, &status);
  char *changed = buffer;
  if (status == U_BUFFER_OVERFLOW_ERROR ||
      status == U_STRING_NOT_TERMINATED_WARNING) {
    changed = length < INT32_MAX ? malloc((size_t)length + 1) : NULL;
    if (!changed) {
      ulocale_close(source);
      return NULL;
    }
    status = U_ZERO_ERROR;
    transform(base, changed, length + 1, &status);
  }

  ULocale *merged = NULL;
  char *result = NULL;
  if (U_SUCCESS(status)) {
    bool different =
        maximize ? strlen(base) != strlen(changed) : strcmp(base, changed) != 0;
    if (different && strcmp(base, name) == 0) {
      name = changed;
    } else if (different) {
      merged = with_locale_base(source, changed, &status);
      name = U_SUCCESS(status) && merged && !ulocale_isBogus(merged)
                 ? ulocale_getLocaleID(merged)
                 : NULL;
    }
    if (name)
      to_language_tag(name, &result);
  }
  if (changed != buffer)
    free(changed);
  ulocale_close(merged);
  ulocale_close(source);
  return result;
}
