#include "tsllvm_icu_number.h"
#include "tsllvm_intl_locale_tag.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/ucal.h>
#include <unicode/udata.h>
#include <unicode/ulocdata.h>
#include <unicode/ustring.h>
#include <unicode/uversion.h>

static int print_formatted(uint16_t *formatted, int32_t length) {
  if (!formatted)
    return 1;
  UErrorCode status = U_ZERO_ERROR;
  char utf8[384];
  u_strToUTF8(utf8, sizeof utf8, NULL, formatted, length, &status);
  free(formatted);
  if (U_FAILURE(status)) {
    fprintf(stderr, "%s\n", u_errorName(status));
    return 1;
  }
  puts(utf8);
  return 0;
}

int main(int argc, char **argv) {
  UErrorCode status = U_ZERO_ERROR;
  udata_setFileAccess(UDATA_NO_FILES, &status);
  UVersionInfo version;
  char text[U_MAX_VERSION_STRING_LENGTH];
  u_getVersion(version);
  u_versionToString(version, text);
  puts(text);
  ulocdata_getCLDRVersion(version, &status);
  u_versionToString(version, text);
  puts(text);
  u_getUnicodeVersion(version);
  u_versionToString(version, text);
  puts(text);
  const char *tz = ucal_getTZDataVersion(&status);
  if (U_FAILURE(status)) {
    fprintf(stderr, "%s\n", u_errorName(status));
    return 1;
  }
  puts(tz);

  const char *locales[] = {"en-US", "de-DE", "en-IN", "ar-EG"};
  const double values[] = {1234567.8915, -0.0, NAN, INFINITY};
  for (size_t locale = 0; locale < sizeof locales / sizeof *locales; ++locale) {
    tsllvm_icu_number_format *formatter =
        tsllvm_icu_number_open(locales[locale], ".### rounding-mode-half-up");
    if (!formatter)
      return 1;
    for (size_t index = 0; index < sizeof values / sizeof *values; ++index) {
      int32_t length;
      uint16_t *formatted =
          tsllvm_icu_number_double(formatter, values[index], &length);
      if (print_formatted(formatted, length) != 0) {
        tsllvm_icu_number_close(formatter);
        return 1;
      }
    }
    const char precise[] = "900719925474099312345.1295";
    int32_t length;
    uint16_t *formatted = tsllvm_icu_number_decimal(
        formatter, precise, sizeof precise - 1, &length);
    tsllvm_icu_number_close(formatter);
    if (print_formatted(formatted, length) != 0)
      return 1;
  }
  for (int i = 1; i < argc; ++i) {
    status = U_ZERO_ERROR;
    UChar tag[256];
    int32_t length = 0;
    u_strFromUTF8(tag, 256, &length, argv[i], -1, &status);
    if (U_FAILURE(status))
      return 1;
    puts(tsllvm_intl_is_locale_tag(tag, (uint32_t)length) ? "valid"
                                                          : "invalid");
  }
  return 0;
}
