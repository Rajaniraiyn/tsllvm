#include "tsllvm_icu_date_range.h"
#include "tsllvm_icu_date_locale.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/udateintervalformat.h>
#include <unicode/udatpg.h>
#include <unicode/uformattedvalue.h>
#include <unicode/uloc.h>

static UDateIntervalFormat *open_interval(const UDateFormat *scalar,
                                          const char *locale, unsigned cycle,
                                          const UChar *zone, int32_t zone_len,
                                          UErrorCode *status) {
  char selected[ULOC_FULLNAME_CAPACITY];
  size_t length = strlen(locale);
  if (length >= sizeof selected) {
    *status = U_ILLEGAL_ARGUMENT_ERROR;
    return NULL;
  }
  memcpy(selected, locale, length + 1);
  if (cycle) {
    static const char *const cycles[] = {[TSLLVM_DATE_H11] = "h11",
                                         [TSLLVM_DATE_H12] = "h12",
                                         [TSLLVM_DATE_H23] = "h23",
                                         [TSLLVM_DATE_H24] = "h24"};
    uloc_setKeywordValue("hours", cycles[cycle], selected, sizeof selected,
                         status);
  }
  if (U_FAILURE(*status))
    return NULL;
  int32_t size = udat_toPattern(scalar, false, NULL, 0, status);
  if (*status != U_BUFFER_OVERFLOW_ERROR || size <= 0 || size == INT32_MAX)
    return NULL;
  UChar *pattern = malloc(((size_t)size + 1) * sizeof *pattern);
  if (!pattern) {
    *status = U_MEMORY_ALLOCATION_ERROR;
    return NULL;
  }
  *status = U_ZERO_ERROR;
  int32_t pattern_length =
      udat_toPattern(scalar, false, pattern, size + 1, status);
  // One skeleton field per run of the bounded date components.
  UChar skeleton[64];
  int32_t fields =
      udatpg_getSkeleton(NULL, pattern, pattern_length, skeleton,
                         sizeof skeleton / sizeof *skeleton, status);
  free(pattern);
  return U_SUCCESS(*status) ? udtitvfmt_open(selected, skeleton, fields, zone,
                                             zone_len, status)
                            : NULL;
}

typedef struct {
  int32_t begin, end;
} date_source;

static bool append_interval_part(tsllvm_icu_date_part_callback append,
                                 void *context, const UChar *text,
                                 const date_source spans[2], int32_t field,
                                 int32_t begin, int32_t end) {
  const char *source = "shared";
  if (spans[0].begin <= begin && end <= spans[0].end)
    source = "startRange";
  else if (spans[1].begin <= begin && end <= spans[1].end)
    source = "endRange";
  const char *type = tsllvm_icu_date_field_name(field);
  return type && append(context, type, text + begin, end - begin, source);
}

static bool emit_interval(const UFormattedValue *formatted, const UChar *text,
                          int32_t length, tsllvm_icu_date_part_callback append,
                          void *context, UErrorCode *status) {
  date_source spans[2] = {0};
  UConstrainedFieldPosition *position = ucfpos_open(status);
  int32_t offset = 0;
  bool ok = true;
  while (ufmtval_nextPosition(formatted, position, status) &&
         U_SUCCESS(*status)) {
    int32_t category = ucfpos_getCategory(position, status);
    int32_t field = ucfpos_getField(position, status), begin, end;
    ucfpos_getIndexes(position, &begin, &end, status);
    if (U_FAILURE(*status) || begin < 0 || end < begin || end > length) {
      ok = false;
      break;
    }
    if (category == UFIELD_CATEGORY_DATE_INTERVAL_SPAN && field >= 0 &&
        field < 2) {
      spans[field] = (date_source){begin, end};
    } else if (category == UFIELD_CATEGORY_DATE) {
      if (offset < begin)
        ok = append_interval_part(append, context, text, spans, -1, offset,
                                  begin);
      if (!ok || !append_interval_part(append, context, text, spans, field,
                                       begin, end)) {
        ok = false;
        break;
      }
      offset = end;
    }
  }
  ucfpos_close(position);
  return ok && U_SUCCESS(*status) &&
         (offset >= length || append_interval_part(append, context, text, spans,
                                                   -1, offset, length));
}

static bool has_interval_span(const UFormattedValue *formatted,
                              UErrorCode *status) {
  UConstrainedFieldPosition *position = ucfpos_open(status);
  ucfpos_constrainCategory(position, UFIELD_CATEGORY_DATE_INTERVAL_SPAN,
                           status);
  bool found = ufmtval_nextPosition(formatted, position, status);
  ucfpos_close(position);
  return found && U_SUCCESS(*status);
}

static bool format_interval(const UFormattedValue *formatted,
                            tsllvm_icu_date_format *scalar, double start,
                            bool parts, tsllvm_icu_date_part_callback append,
                            void *context, UErrorCode *status) {
  bool interval = has_interval_span(formatted, status);
  if (U_FAILURE(*status))
    return false;
  if (!interval) {
    if (parts)
      return tsllvm_icu_date_emit_parts(scalar, start, append, context,
                                        "shared");
    int32_t length;
    UChar *text = tsllvm_icu_date_format_value(scalar, start, &length);
    bool ok = text && append(context, NULL, text, length, NULL);
    free(text);
    return ok;
  }
  int32_t length;
  const UChar *original = ufmtval_getString(formatted, &length, status);
  if (U_FAILURE(*status) || length <= 0)
    return false;
  UChar *text = malloc((size_t)length * sizeof *text);
  if (!text)
    return false;
  memcpy(text, original, (size_t)length * sizeof *text);
  tsllvm_icu_date_normalize_spaces(text, length);
  bool ok =
      parts ? emit_interval(formatted, text, length, append, context, status)
            : append(context, NULL, text, length, NULL);
  free(text);
  return ok;
}

int32_t tsllvm_icu_date_range(const char *locale, const char *fields,
                              int32_t flags, const uint16_t *zone,
                              int32_t zone_length, double start, double end,
                              int32_t parts,
                              tsllvm_icu_date_part_callback append,
                              void *context) {
  tsllvm_icu_date_format *scalar =
      tsllvm_icu_date_open_options(locale, fields, flags, zone, zone_length);
  if (!scalar)
    return 0;
  UErrorCode status = U_ZERO_ERROR;
  UDateFormat *date = (UDateFormat *)scalar;
  UDateIntervalFormat *interval = open_interval(
      date, locale, (unsigned)flags >> 6, zone, zone_length, &status);
  bool ok = false;
  if (interval && U_SUCCESS(status)) {
    UFormattedDateInterval *result = udtitvfmt_openResult(&status);
    UCalendar *first = ucal_clone(udat_getCalendar(date), &status);
    UCalendar *second = ucal_clone(udat_getCalendar(date), &status);
    ucal_setMillis(first, start, &status);
    ucal_setMillis(second, end, &status);
    udtitvfmt_formatCalendarToResult(interval, first, second, result, &status);
    const UFormattedValue *value = udtitvfmt_resultAsValue(result, &status);
    ok = U_SUCCESS(status) &&
         format_interval(value, scalar, start, parts, append, context, &status);
    ucal_close(first);
    ucal_close(second);
    udtitvfmt_closeResult(result);
  }
  udtitvfmt_close(interval);
  tsllvm_icu_date_close(scalar);
  return ok;
}
