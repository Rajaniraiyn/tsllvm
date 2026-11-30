#include "tsllvm_icu_locale.h"
#include "tsllvm_icu_provider.h"
#include "tsllvm_intl_locale_tag.h"

#include <stdlib.h>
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

enum tsllvm_icu_locale_status
tsllvm_icu_locale_canonicalize(const uint16_t *input, uint32_t length,
                               char **out) {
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

  const char *name = ulocale_getLocaleID(verified);
  int32_t needed = uloc_toLanguageTag(name, NULL, 0, false, &status);
  if (status != U_BUFFER_OVERFLOW_ERROR || needed <= 0 || needed == INT32_MAX) {
    ulocale_close(verified);
    return tag_error(status);
  }
  char *tag = malloc((size_t)needed + 1);
  if (!tag) {
    ulocale_close(verified);
    return TSLLVM_ICU_LOCALE_ERROR;
  }
  status = U_ZERO_ERROR;
  uloc_toLanguageTag(name, tag, needed + 1, false, &status);
  ulocale_close(verified);
  if (U_FAILURE(status)) {
    free(tag);
    return tag_error(status);
  }
  *out = tag;
  return TSLLVM_ICU_LOCALE_OK;
}
