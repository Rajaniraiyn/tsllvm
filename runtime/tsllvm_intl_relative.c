// Included by tsllvm_rt.c.
#include "tsllvm_icu_relative.h"

typedef uint16_t *(*intl_relative_format_fn)(double, int32_t, int32_t *);

static int32_t relative_unit(const tsstr *unit) {
  static const char *const names[TSLLVM_REL_UNIT_COUNT] = {
      [TSLLVM_REL_SECOND] = "second",   [TSLLVM_REL_MINUTE] = "minute",
      [TSLLVM_REL_HOUR] = "hour",       [TSLLVM_REL_DAY] = "day",
      [TSLLVM_REL_WEEK] = "week",       [TSLLVM_REL_MONTH] = "month",
      [TSLLVM_REL_QUARTER] = "quarter", [TSLLVM_REL_YEAR] = "year",
  };
  for (int32_t i = 0; i < TSLLVM_REL_UNIT_COUNT; ++i) {
    size_t len = strlen(names[i]);
    if (unit->len != len && (unit->len != len + 1 || unit->units[len] != 's'))
      continue;
    size_t j = 0;
    while (j < len && unit->units[j] == (uint8_t)names[i][j])
      ++j;
    if (j == len)
      return i;
  }
  return -1;
}

tsv tsllvm_rt_intl_relative_en_us(intl_relative_format_fn format, tsv value,
                                  tsv unit) {
  tsv numeric = tsllvm_rt_unary_plus(value);
  if (numeric == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  tsstr *unit_name = to_string(unit);
  if (!unit_name)
    return TSV_EXCEPTION;
  double time = to_d(numeric);
  if (!isfinite(time))
    return string_range_error("Value need to be finite number for "
                              "Intl.RelativeTimeFormat.prototype.format()");

  int32_t kind = relative_unit(unit_name);
  if (kind < 0) {
    tsstr *prefix = ascii("Invalid unit argument for "
                          "Intl.RelativeTimeFormat.prototype.format() '");
    if (unit_name->len >= MAX_STRING_LENGTH - prefix->len)
      return string_range_error("Invalid string length");
    tsstr *message = str_concat(str_concat(prefix, unit_name), ascii("'"));
    tsllvm_rt_error_constructor(RANGE_ERROR);
    tsllvm_rt_raise(make_error(RANGE_ERROR, from_str(message), TSV_UNDEFINED));
    return TSV_EXCEPTION;
  }

  int32_t length = 0;
  uint16_t *units = format(time, kind, &length);
  if (!units) {
    type_error("ICU error");
    return TSV_EXCEPTION;
  }
  tsstr *result = str_alloc((uint32_t)length);
  memcpy(result->units, units, (size_t)length * sizeof(*units));
  free(units);
  return from_str(result);
}
