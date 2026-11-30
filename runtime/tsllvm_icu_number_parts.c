#include "tsllvm_icu_number_parts.h"
#include "tsllvm_icu_number.h"
#include "tsllvm_icu_number_fields.h"

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unicode/unum.h>
#include <unicode/unumberformatter.h>

typedef struct {
  int32_t begin, end, field;
} number_region;

static int compare_regions(const void *left, const void *right) {
  const number_region *a = left, *b = right;
  if (a->begin != b->begin)
    return a->begin - b->begin;
  if (a->end != b->end)
    return b->end - a->end;
  return a->field - b->field;
}

static const char *number_part_type(int32_t field, bool is_nan, bool is_unit,
                                    const UChar *text, int32_t length) {
  switch (field) {
  case -1:
    return "literal";
  case UNUM_INTEGER_FIELD:
    if (is_nan)
      return "nan";
    if (text[0] == 0x221e ||
        (length == 3 && text[0] == 'I' && text[1] == 'N' && text[2] == 'F'))
      return "infinity";
    return "integer";
  case UNUM_FRACTION_FIELD:
    return "fraction";
  case UNUM_DECIMAL_SEPARATOR_FIELD:
    return "decimal";
  case UNUM_GROUPING_SEPARATOR_FIELD:
    return "group";
  case UNUM_CURRENCY_FIELD:
    return "currency";
  case UNUM_PERCENT_FIELD:
    return is_unit ? "unit" : "percentSign";
  case UNUM_SIGN_FIELD:
    return text[0] == '+' ? "plusSign" : "minusSign";
  case UNUM_EXPONENT_SYMBOL_FIELD:
    return "exponentSeparator";
  case UNUM_EXPONENT_SIGN_FIELD:
    return "exponentMinusSign";
  case UNUM_EXPONENT_FIELD:
    return "exponentInteger";
  case UNUM_COMPACT_FIELD:
    return "compact";
  case UNUM_MEASURE_UNIT_FIELD:
    return "unit";
  case UNUM_APPROXIMATELY_SIGN_FIELD:
    return "approximatelySign";
  default:
    return NULL;
  }
}

static bool collect_regions(const UFormattedValue *formatted, int32_t length,
                            number_region **out, size_t *count,
                            number_region *ranges, UErrorCode *status) {
  size_t capacity = 16;
  number_region *regions = malloc(capacity * sizeof *regions);
  if (!regions)
    return false;
  regions[0] = (number_region){0, length, -1};
  size_t size = 1;
  UConstrainedFieldPosition *position = ucfpos_open(status);
  bool valid = true;
  while (ufmtval_nextPosition(formatted, position, status) &&
         U_SUCCESS(*status)) {
    int32_t begin, end;
    ucfpos_getIndexes(position, &begin, &end, status);
    int32_t field = ucfpos_getField(position, status);
    int32_t category = ucfpos_getCategory(position, status);
    if (U_FAILURE(*status) || begin < 0 || end > length || begin > end) {
      valid = false;
      break;
    }
    if (category == UFIELD_CATEGORY_NUMBER_RANGE_SPAN && ranges && field >= 0 &&
        field < 2)
      ranges[field] = (number_region){begin, end, field};
    if (category != UFIELD_CATEGORY_NUMBER)
      continue;
    if (begin == end)
      continue;
    if (size == capacity) {
      if (capacity > SIZE_MAX / 2 / sizeof *regions) {
        valid = false;
        break;
      }
      capacity *= 2;
      number_region *more = realloc(regions, capacity * sizeof *regions);
      if (!more) {
        valid = false;
        break;
      }
      regions = more;
    }
    regions[size++] = (number_region){begin, end, field};
  }
  ucfpos_close(position);
  if (!valid || U_FAILURE(*status)) {
    free(regions);
    return false;
  }
  *out = regions;
  *count = size;
  return true;
}

static bool partition_number(number_region *regions, size_t count,
                             const UChar *text, int32_t length, bool is_nan,
                             bool is_unit, const number_region *ranges,
                             tsllvm_icu_number_part_callback append,
                             void *context) {
  qsort(regions, count, sizeof *regions, compare_regions);
  size_t *active = malloc(count * sizeof *active);
  if (!active)
    return false;
  size_t next = 0, active_count = 0;
  int32_t offset = 0;
  bool success = true;
  while (offset < length) {
    while (active_count && regions[active[active_count - 1]].end <= offset)
      --active_count;
    while (next < count && regions[next].begin <= offset)
      active[active_count++] = next++;
    const number_region *field = &regions[active[active_count - 1]];
    int32_t end = field->end;
    if (next < count && regions[next].begin < end)
      end = regions[next].begin;
    const char *type = number_part_type(field->field, is_nan, is_unit,
                                        text + offset, end - offset);
    const char *source = NULL;
    if (ranges) {
      source = "shared";
      if (ranges[0].begin <= offset && end <= ranges[0].end)
        source = "startRange";
      else if (ranges[1].begin <= offset && end <= ranges[1].end)
        source = "endRange";
    }
    if (!type || !append(context, type, text + offset, end - offset, source)) {
      success = false;
      break;
    }
    offset = end;
  }
  free(active);
  return success;
}

bool tsllvm_icu_number_fields(const UFormattedValue *formatted,
                              const char *skeleton, bool nan, bool range,
                              tsllvm_icu_number_part_callback append,
                              void *context, UErrorCode *status) {
  int32_t length = 0;
  const UChar *text = ufmtval_getString(formatted, &length, status);
  if (U_FAILURE(*status) || length == 0)
    return U_SUCCESS(*status);
  number_region *regions = NULL;
  number_region sources[2] = {0};
  size_t count = 0;
  bool is_unit = skeleton && strncmp(skeleton, "unit/", 5) == 0;
  number_region *ranges = range ? sources : NULL;
  bool valid =
      collect_regions(formatted, length, &regions, &count, ranges, status) &&
      partition_number(regions, count, text, length, nan, is_unit, ranges,
                       append, context);
  free(regions);
  return valid;
}

static int32_t number_parts(tsllvm_icu_number_format *formatter,
                            const char *skeleton, double value,
                            const char *decimal, int32_t size,
                            tsllvm_icu_number_part_callback append,
                            void *context) {
  if (!formatter)
    return 0;
  UErrorCode status = U_ZERO_ERROR;
  UFormattedNumber *number = unumf_openResult(&status);
  if (decimal)
    unumf_formatDecimal((UNumberFormatter *)formatter, decimal, size, number,
                        &status);
  else
    unumf_formatDouble((UNumberFormatter *)formatter, value, number, &status);
  const UFormattedValue *formatted = unumf_resultAsValue(number, &status);
  bool valid =
      U_SUCCESS(status) &&
      tsllvm_icu_number_fields(formatted, skeleton, !decimal && isnan(value),
                               false, append, context, &status);
  unumf_closeResult(number);
  tsllvm_icu_number_close(formatter);
  return valid;
}

int32_t tsllvm_icu_number_parts_at_locale(
    const char *locale, const char *skeleton, double value, const char *decimal,
    int32_t size, tsllvm_icu_number_part_callback append, void *context) {
  return number_parts(tsllvm_icu_number_open_at_locale(locale, skeleton),
                      skeleton, value, decimal, size, append, context);
}

int32_t tsllvm_icu_number_parts_en_us(const char *skeleton, double value,
                                      const char *decimal, int32_t size,
                                      tsllvm_icu_number_part_callback append,
                                      void *context) {
  return number_parts(tsllvm_icu_number_open_en_us(skeleton), skeleton, value,
                      decimal, size, append, context);
}
