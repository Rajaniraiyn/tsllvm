#include "tsllvm_icu_date_info.h"
#include "tsllvm_icu_buffer.h"
#include "tsllvm_icu_date.h"
#include "tsllvm_icu_date_locale.h"
#include "tsllvm_icu_timezone.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/ucal.h>
#include <unicode/udat.h>
#include <unicode/uloc.h>
#include <unicode/unumsys.h>
#include <unicode/ustring.h>

typedef struct {
  tsllvm_icu_date_option_callback append;
  void *context;
} date_resolved_output;

static void date_text(date_resolved_output out, const char *key,
                      const char *ascii) {
  UChar units[ULOC_FULLNAME_CAPACITY];
  size_t length = strlen(ascii);
  for (size_t i = 0; i < length; ++i)
    units[i] = (unsigned char)ascii[i];
  out.append(out.context, key, TSLLVM_DATE_OPTION_STRING, units,
             (int32_t)length, 0);
}

static bool date_public_language_tag(const char *locale, char *tag,
                                     const char *hour, bool override) {
  char visible[ULOC_FULLNAME_CAPACITY];
  size_t length = strlen(locale);
  if (length >= sizeof visible)
    return false;
  memcpy(visible, locale, length + 1);
  UErrorCode status = U_ZERO_ERROR;
  if (override) {
    char old_hour[4] = {0};
    uloc_getKeywordValue(visible, "hours", old_hour, sizeof old_hour, &status);
    if (!hour || strcmp(hour, old_hour) != 0)
      uloc_setKeywordValue("hours", NULL, visible, sizeof visible, &status);
  }
  uloc_toLanguageTag(visible, tag, ULOC_FULLNAME_CAPACITY, false, &status);
  return U_SUCCESS(status) && status != U_STRING_NOT_TERMINATED_WARNING;
}

static void date_resolved_zone(date_resolved_output out,
                               const UCalendar *calendar) {
  UChar id[TSLLVM_DATE_ZONE_CAPACITY];
  UChar canonical[TSLLVM_DATE_ZONE_CAPACITY];
  UErrorCode status = U_ZERO_ERROR;
  ucal_getTimeZoneID(calendar, id, TSLLVM_DATE_ZONE_CAPACITY, &status);
  if (U_SUCCESS(status) && status != U_STRING_NOT_TERMINATED_WARNING) {
    if (u_strcmp(id, u"GMT") == 0) {
      date_text(out, "timeZone", "+00:00");
      return;
    }
    int32_t length = ucal_getCanonicalTimeZoneID(
        id, -1, canonical, TSLLVM_DATE_ZONE_CAPACITY, NULL, &status);
    if (U_SUCCESS(status) && status != U_STRING_NOT_TERMINATED_WARNING) {
      if (u_strcmp(canonical, u"Etc/UTC") == 0 ||
          u_strcmp(canonical, u"Etc/GMT") == 0) {
        date_text(out, "timeZone", "UTC");
      } else {
        int32_t skip =
            length >= 3 && u_strncmp(canonical, u"GMT", 3) == 0 ? 3 : 0;
        out.append(out.context, "timeZone", TSLLVM_DATE_OPTION_STRING,
                   canonical + skip, length - skip, 0);
      }
      return;
    }
  }
  out.append(out.context, "timeZone", TSLLVM_DATE_OPTION_UNDEFINED, NULL, 0, 0);
}

typedef struct {
  const UChar *pattern;
  const char *value;
} date_field_width;

static void date_field_width_for_pattern(date_resolved_output out,
                                         const UChar *pattern,
                                         const char *field,
                                         const date_field_width *widths) {
  for (size_t i = 0; widths[i].pattern; ++i)
    if (u_strstr(pattern, widths[i].pattern)) {
      date_text(out, field, widths[i].value);
      return;
    }
}

static bool date_resolved_fields(date_resolved_output out,
                                 const UDateFormat *format) {
  UErrorCode status = U_ZERO_ERROR;
  int32_t needed = udat_toPattern(format, false, NULL, 0, &status);
  int32_t capacity = tsllvm_icu_preflight_capacity(status, needed);
  if (!capacity)
    return false;
  UChar *pattern = malloc((size_t)capacity * sizeof *pattern);
  if (!pattern)
    return false;
  status = U_ZERO_ERROR;
  int32_t length = udat_toPattern(format, false, pattern, capacity, &status);
  if (U_FAILURE(status)) {
    free(pattern);
    return false;
  }

#define WIDTHS(key, ...)                                                       \
  date_field_width_for_pattern(                                                \
      out, pattern, key,                                                       \
      (const date_field_width[]){__VA_ARGS__, {NULL, NULL}})
#define WORDS(w)                                                               \
  {u##w u##w u##w u##w u##w, "narrow"}, {u##w u##w u##w u##w, "long"},         \
      {u##w u##w u##w, "short"}
#define DIGITS(w) {u##w u##w, "2-digit"}, {u##w, "numeric"}
  WIDTHS("weekday", WORDS("E"), WORDS("c"));
  WIDTHS("era", WORDS("G"));
  WIDTHS("year", DIGITS("y"));
  WIDTHS("month", WORDS("M"), DIGITS("M"), WORDS("L"), DIGITS("L"));
  WIDTHS("day", DIGITS("d"));
  WIDTHS("dayPeriod", {u"BBBBB", "narrow"}, {u"bbbbb", "narrow"},
         {u"BBBB", "long"}, {u"bbbb", "long"}, {u"B", "short"},
         {u"b", "short"});
  WIDTHS("hour", DIGITS("H"), DIGITS("h"), DIGITS("k"), DIGITS("K"));
  WIDTHS("minute", DIGITS("m"));
  WIDTHS("second", DIGITS("s"));
  int32_t fractional = 0;
  for (int32_t i = 0; i < length && fractional < 3; ++i)
    if (pattern[i] == 'S')
      ++fractional;
  if (fractional)
    out.append(out.context, "fractionalSecondDigits", TSLLVM_DATE_OPTION_NUMBER,
               NULL, 0, fractional);
  WIDTHS("timeZoneName", {u"zzzz", "long"}, {u"z", "short"},
         {u"OOOO", "longOffset"}, {u"O", "shortOffset"},
         {u"vvvv", "longGeneric"}, {u"v", "shortGeneric"});
#undef DIGITS
#undef WORDS
#undef WIDTHS

  free(pattern);
  return true;
}

int32_t tsllvm_icu_date_describe(const char *locale, const char *public_locale,
                                 const char *fields, int32_t flags,
                                 const uint16_t *zone, int32_t zone_length,
                                 int32_t hour_override,
                                 tsllvm_icu_date_option_callback append,
                                 void *context) {
  tsllvm_icu_date_format *formatted =
      tsllvm_icu_date_open_options(locale, fields, flags, zone, zone_length);
  if (!formatted)
    return 0;
  static const char *const cycles[] = {NULL, "h11", "h12", "h23", "h24"};
  unsigned cycle = (unsigned)flags >> 6;
  const UDateFormat *format = (const UDateFormat *)formatted;
  const UCalendar *calendar = udat_getCalendar(format);
  char tag[ULOC_FULLNAME_CAPACITY];
  UErrorCode status = U_ZERO_ERROR;
  const char *calendar_name = ucal_getType(calendar, &status);
  if (U_FAILURE(status) ||
      !date_public_language_tag(public_locale, tag, cycles[cycle],
                                hour_override)) {
    tsllvm_icu_date_close(formatted);
    return 0;
  }
  if (strcmp(calendar_name, "gregorian") == 0)
    calendar_name = "gregory";
  else if (strcmp(calendar_name, "ethiopic-amete-alem") == 0)
    calendar_name = "ethioaa";
  date_resolved_output out = {append, context};
  date_text(out, "locale", tag);
  date_text(out, "calendar", calendar_name);
  UNumberingSystem *system = unumsys_open(locale, &status);
  if (U_SUCCESS(status) && system)
    date_text(out, "numberingSystem", unumsys_getName(system));
  unumsys_close(system);
  date_resolved_zone(out, calendar);
  if (cycle) {
    date_text(out, "hourCycle", cycles[cycle]);
    append(context, "hour12", TSLLVM_DATE_OPTION_BOOLEAN, NULL, 0,
           cycle <= TSLLVM_DATE_H12);
  }
  unsigned date_style = flags & 7, time_style = (flags >> 3) & 7;
  static const char *const styles[] = {NULL, "full", "long", "medium", "short"};
  bool ok = true;
  if (!date_style && !time_style)
    ok = date_resolved_fields(out, format);
  if (date_style)
    date_text(out, "dateStyle", styles[date_style]);
  if (time_style)
    date_text(out, "timeStyle", styles[time_style]);
  tsllvm_icu_date_close(formatted);
  return ok;
}
