#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unicode/ucal.h>
#include <unicode/udata.h>
#include <unicode/ulocdata.h>
#include <unicode/unumberformatter.h>
#include <unicode/ustring.h>
#include <unicode/uversion.h>

static int format(const UNumberFormatter *formatter, double value) {
  UErrorCode status = U_ZERO_ERROR;
  UFormattedNumber *result = unumf_openResult(&status);
  unumf_formatDouble(formatter, value, result, &status);
  UChar utf16[128];
  int32_t length = unumf_resultToString(result, utf16, 128, &status);
  unumf_closeResult(result);
  char utf8[384];
  u_strToUTF8(utf8, sizeof utf8, NULL, utf16, length, &status);
  if (U_FAILURE(status)) {
    fprintf(stderr, "%s\n", u_errorName(status));
    return 1;
  }
  puts(utf8);
  return 0;
}

int main(void) {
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

  const UChar skeleton[] = u".### rounding-mode-half-up";
  const char *locales[] = {"en-US", "de-DE", "en-IN", "ar-EG"};
  const double values[] = {1234567.8915, -0.0, NAN, INFINITY};
  for (size_t locale = 0; locale < sizeof locales / sizeof *locales; ++locale) {
    UNumberFormatter *formatter =
        unumf_openForSkeletonAndLocale(skeleton, -1, locales[locale], &status);
    if (U_FAILURE(status)) {
      fprintf(stderr, "%s\n", u_errorName(status));
      return 1;
    }
    for (size_t index = 0; index < sizeof values / sizeof *values; ++index) {
      if (format(formatter, values[index]) != 0) {
        unumf_close(formatter);
        return 1;
      }
    }
    unumf_close(formatter);
  }
  return 0;
}
