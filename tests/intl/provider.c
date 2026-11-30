#include "tsllvm_icu_collator.h"
#include "tsllvm_icu_date.h"
#include "tsllvm_icu_locale.h"
#include "tsllvm_icu_number.h"
#include "tsllvm_icu_provider.h"
#include "tsllvm_intl_lookup.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/ucal.h>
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
  if (!tsllvm_icu_init())
    return 1;
  UErrorCode status = U_ZERO_ERROR;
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
  bool number_only = argc > 1 && strcmp(argv[1], "--number-data") == 0;
  bool date_only = argc > 1 && strcmp(argv[1], "--date-only") == 0;
  bool collation_only = argc > 1 && strcmp(argv[1], "--collator-only") == 0;
  bool all_services = !number_only && !date_only && !collation_only;
  const char *tz =
      all_services || date_only ? ucal_getTZDataVersion(&status) : NULL;
  if (U_FAILURE(status)) {
    fprintf(stderr, "%s\n", u_errorName(status));
    return 1;
  }
  if (tz)
    puts(tz);

  const char *locales[] = {"en-US", "de-DE", "en-IN", "ar-EG"};
  const double values[] = {1234567.8915, -0.0, NAN, INFINITY};
  size_t locale_count = number_only    ? (size_t)(argc - 2)
                        : all_services ? sizeof locales / sizeof *locales
                                       : 0;
  for (size_t locale = 0; locale < locale_count; ++locale) {
    const char *tag = number_only ? argv[locale + 2] : locales[locale];
    tsllvm_icu_number_format *formatter =
        tsllvm_icu_number_open(tag, ".### rounding-mode-half-up");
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
  if (all_services || date_only) {
    const UChar utc[] = u"UTC";
    const UChar new_york[] = u"America/New_York";
    const UChar time_fields[] = u"yMdHms";
    const UChar date_fields[] = u"yMd";
    tsllvm_icu_date_format *historical =
        tsllvm_icu_date_open("en-US", "en-US", utc, -1, date_fields, -1);
    tsllvm_icu_date_format *dst =
        tsllvm_icu_date_open("en-GB", "en-GB", new_york, -1, time_fields, -1);
    if (!historical || !dst) {
      tsllvm_icu_date_close(historical);
      tsllvm_icu_date_close(dst);
      return 1;
    }
    int32_t left_length, right_length;
    uint16_t *left = tsllvm_icu_date_format_value(historical, -14830992000000.0,
                                                  &left_length);
    uint16_t *right =
        tsllvm_icu_date_format_value(dst, 1710055800000.0, &right_length);
    tsllvm_icu_date_close(historical);
    tsllvm_icu_date_close(dst);
    int left_status = print_formatted(left, left_length);
    int right_status = print_formatted(right, right_length);
    if (left_status || right_status)
      return 1;
  }
  if (all_services || collation_only) {
    tsllvm_icu_collation_options options = {
        .sensitivity = TSLLVM_ICU_SENSITIVITY_BASE,
        .numeric = TSLLVM_ICU_SWITCH_ON,
        .ignore_punctuation = TSLLVM_ICU_SWITCH_ON,
    };
    tsllvm_icu_collator *collator = tsllvm_icu_collator_open("sv-SE", options);
    if (!collator)
      return 1;
    printf("%d\n", tsllvm_icu_collator_compare(collator, u"ä", 1, u"z", 1));
    printf("%d\n",
           tsllvm_icu_collator_compare(collator, u"fil-2", 5, u"fil 10", 6));
    printf("%d\n", tsllvm_icu_collator_compare(collator, u"Ä", 1, u"ä", 2));
    printf("%d\n",
           tsllvm_icu_collator_compare(collator, u"abc\0x", 5, u"abc\0y", 5));
    tsllvm_icu_collator_close(collator);
  }
  if (!all_services)
    return 0;
  const char *available[] = {"en", "en-US", "fr", "fr-FR"};
  const char *with_unicode[] = {"zz", "en-Latn-XY-u-nu-arab"};
  const char *with_private_use[] = {"en-US-x-u-nu-arab"};
  tsllvm_intl_locale_match match;
  if (!tsllvm_intl_lookup(available, 4, with_unicode, 2, &match) ||
      !match.locale || !match.extension)
    return 1;
  printf("%s%.*s\n", match.locale, (int)match.extension_length,
         match.extension);
  if (!tsllvm_intl_lookup(available, 4, with_private_use, 1, &match) ||
      !match.locale || match.extension)
    return 1;
  puts(match.locale);
  for (int i = 1; i < argc; ++i) {
    status = U_ZERO_ERROR;
    UChar tag[256];
    int32_t length = 0;
    u_strFromUTF8(tag, 256, &length, argv[i], -1, &status);
    if (U_FAILURE(status))
      return 1;
    char *canonical;
    enum tsllvm_icu_locale_status result =
        tsllvm_icu_locale_canonicalize(tag, (uint32_t)length, &canonical);
    if (result == TSLLVM_ICU_LOCALE_ERROR)
      return 1;
    puts(result == TSLLVM_ICU_LOCALE_OK ? canonical : "invalid");
    free(canonical);
  }
  return 0;
}
