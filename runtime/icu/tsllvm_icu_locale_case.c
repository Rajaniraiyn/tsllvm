#include "tsllvm_icu_locale_case.h"
#include "../abi/tsllvm_layout.h"
#include "tsllvm_icu_buffer.h"
#include "tsllvm_icu_provider.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/uloc.h>
#include <unicode/ustring.h>

static const char *case_language(const char *locale) {
  if (strcspn(locale, "-_@") != 2)
    return "";
  static const char *const special[] = {"tr", "az", "lt", "el"};
  for (size_t i = 0; i < sizeof special / sizeof *special; ++i)
    if (memcmp(locale, special[i], 2) == 0)
      return special[i];
  return "";
}

uint16_t *tsllvm_icu_locale_case(const char *tag, const uint16_t *text,
                                 int32_t length, int32_t *output_length) {
  *output_length = 0;
  if (!tsllvm_icu_init())
    return NULL;
  const char *locale = case_language(tag ? tag : uloc_getDefault());
  UErrorCode status = U_ZERO_ERROR;
  int32_t size = u_strToUpper(NULL, 0, text, length, locale, &status);
  if (!tsllvm_icu_preflight_ok(status))
    return NULL;
  if (size < 0 || (uint32_t)size > TSLLVM_MAX_STRING_LENGTH) {
    *output_length = -1;
    return NULL;
  }
  int32_t capacity = tsllvm_icu_terminated_capacity(size);
  uint16_t *result = malloc((size_t)capacity * sizeof *result);
  if (!result)
    return NULL;
  status = U_ZERO_ERROR;
  *output_length =
      u_strToUpper(result, capacity, text, length, locale, &status);
  if (U_FAILURE(status)) {
    free(result);
    return NULL;
  }
  return result;
}
