// Included by tsllvm_rt.c.
#include "tsllvm_icu_relative.h"

typedef uint16_t *(*intl_relative_format_fn)(double, int32_t, int32_t,
                                             int32_t *);
typedef uint16_t *(*intl_relative_locale_format_fn)(const char *, double,
                                                    int32_t, int32_t,
                                                    int32_t *);
typedef char *(*intl_relative_locale_resolver)(const char *const *, size_t,
                                               const char *);

static tsv relative_style(tsv object) {
  const char *service = "Intl.RelativeTimeFormat";
  static const char *const styles[] = {"long", "short", "narrow"};
  static const char *const numerics[] = {"always", "auto"};
  if (object == TSV_UNDEFINED)
    return from_d(0);
  int32_t style = intl_string_option(object, service, "style", styles, 3, 0);
  if (style < 0)
    return TSV_EXCEPTION;
  int32_t numeric =
      intl_string_option(object, service, "numeric", numerics, 2, 0);
  return numeric < 0 ? TSV_EXCEPTION : from_d(style | (numeric << 2));
}

tsv tsllvm_rt_intl_relative_configure(intl_canonicalizer canonicalize,
                                      intl_relative_locale_resolver resolve,
                                      tsv locales, tsv options, tsv *flags) {
  intl_locale_list list = {0};
  if (!gather_locales(canonicalize, locales, &list)) {
    free_locale_list(&list);
    return TSV_EXCEPTION;
  }
  const char *service = "Intl.RelativeTimeFormat";
  tsv object = intl_coerce_options(options, service);
  tsv numbering = TSV_UNDEFINED;
  if (object != TSV_EXCEPTION && object != TSV_UNDEFINED)
    numbering = intl_validate_locale_matcher(object, service)
                    ? intl_read_numbering_system(object)
                    : TSV_EXCEPTION;
  if (object == TSV_EXCEPTION || numbering == TSV_EXCEPTION) {
    free_locale_list(&list);
    return TSV_EXCEPTION;
  }
  char *system =
      numbering == TSV_UNDEFINED ? NULL : copy_intl_locale(numbering);
  char *locale =
      (system || numbering == TSV_UNDEFINED)
          ? resolve((const char *const *)list.tags, list.count, system)
          : NULL;
  free_locale_list(&list);
  free(system);
  if (!locale)
    return range_error("ICU error");
  *flags = relative_style(object);
  if (*flags == TSV_EXCEPTION) {
    free(locale);
    return TSV_EXCEPTION;
  }
  tsv result = from_str(str_from_ascii(locale, strlen(locale)));
  free(locale);
  return result;
}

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

static bool relative_arguments(tsv value, tsv unit, double *time,
                               int32_t *kind) {
  tsv numeric = tsllvm_rt_unary_plus(value);
  if (numeric == TSV_EXCEPTION)
    return false;
  tsstr *unit_name = to_string(unit);
  if (!unit_name)
    return false;
  *time = to_d(numeric);
  if (!isfinite(*time)) {
    range_error("Value need to be finite number for "
                "Intl.RelativeTimeFormat.prototype.format()");
    return false;
  }
  *kind = relative_unit(unit_name);
  if (*kind < 0) {
    tsstr *prefix = ascii("Invalid unit argument for "
                          "Intl.RelativeTimeFormat.prototype.format() '");
    if (unit_name->len >= TSLLVM_MAX_STRING_LENGTH - prefix->len) {
      range_error("Invalid string length");
    } else {
      tsstr *message = str_concat(str_concat(prefix, unit_name), ascii("'"));
      throw_boxed_error(RANGE_ERROR, from_str(message));
    }
    return false;
  }
  return true;
}

static tsv relative_string(uint16_t *units, int32_t length) {
  if (!units) {
    type_error("ICU error");
    return TSV_EXCEPTION;
  }
  tsstr *result = str_alloc((uint32_t)length);
  memcpy(result->units, units, (size_t)length * sizeof(*units));
  free(units);
  return from_str(result);
}

tsv tsllvm_rt_intl_relative_en_us(intl_relative_format_fn format,
                                  int32_t options, tsv value, tsv unit) {
  double time;
  int32_t kind;
  if (!relative_arguments(value, unit, &time, &kind))
    return TSV_EXCEPTION;
  int32_t length = 0;
  uint16_t *units = format(time, kind, options, &length);
  return relative_string(units, length);
}

tsv tsllvm_rt_intl_relative_at_locale(intl_relative_locale_format_fn format,
                                      tsv locale, tsv options, tsv value,
                                      tsv unit) {
  double time;
  int32_t kind;
  if (!relative_arguments(value, unit, &time, &kind))
    return TSV_EXCEPTION;
  char *tag = copy_intl_locale(locale);
  if (!tag)
    return range_error("ICU error");
  int32_t length = 0;
  uint16_t *units = format(tag, time, kind, (int32_t)to_d(options), &length);
  free(tag);
  return relative_string(units, length);
}
