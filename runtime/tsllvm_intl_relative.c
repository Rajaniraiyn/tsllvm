// Included by tsllvm_rt.c.
#include "tsllvm_icu_relative.h"

typedef uint16_t *(*intl_relative_format_fn)(double, int32_t, int32_t,
                                             int32_t *);
typedef uint16_t *(*intl_relative_locale_format_fn)(const char *, double,
                                                    int32_t, int32_t,
                                                    int32_t *);
typedef char *(*intl_relative_locale_resolver)(const char *const *, size_t,
                                               const char *, char **);
typedef int32_t (*intl_relative_parts_fn)(double, int32_t, int32_t,
                                          tsllvm_icu_relative_part_callback,
                                          void *);
typedef int32_t (*intl_relative_locale_parts_fn)(
    const char *, double, int32_t, int32_t, tsllvm_icu_relative_part_callback,
    void *);

static const char *const relative_styles[] = {"long", "short", "narrow"};
static const char *const relative_numerics[] = {"always", "auto"};

static tsv relative_style(tsv object) {
  const char *service = "Intl.RelativeTimeFormat";
  if (object == TSV_UNDEFINED)
    return from_d(0);
  int32_t style =
      intl_string_option(object, service, "style", relative_styles, 3, 0);
  if (style < 0)
    return TSV_EXCEPTION;
  int32_t numeric =
      intl_string_option(object, service, "numeric", relative_numerics, 2, 0);
  return numeric < 0 ? TSV_EXCEPTION : from_d(style | (numeric << 2));
}

static tsv configure_relative_time(intl_canonicalizer canonicalize,
                                   intl_relative_locale_resolver resolve,
                                   tsv locales, tsv options, tsv *flags,
                                   tsv *public_locale) {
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
  char *public_tag = NULL;
  char *locale = (system || numbering == TSV_UNDEFINED)
                     ? resolve((const char *const *)list.tags, list.count,
                               system, public_locale ? &public_tag : NULL)
                     : NULL;
  free_locale_list(&list);
  free(system);
  if (!locale)
    return range_error("ICU error");
  *flags = relative_style(object);
  if (*flags == TSV_EXCEPTION) {
    free(public_tag);
    free(locale);
    return TSV_EXCEPTION;
  }
  tsv result = from_str(str_from_ascii(locale, strlen(locale)));
  free(locale);
  if (public_locale) {
    *public_locale = from_str(str_from_ascii(public_tag, strlen(public_tag)));
    free(public_tag);
  }
  return result;
}

tsv tsllvm_rt_intl_relative_configure(intl_canonicalizer canonicalize,
                                      intl_relative_locale_resolver resolve,
                                      tsv locales, tsv options, tsv *flags) {
  return configure_relative_time(canonicalize, resolve, locales, options, flags,
                                 NULL);
}

static const char *const relative_units[TSLLVM_REL_UNIT_COUNT] = {
    [TSLLVM_REL_SECOND] = "second",   [TSLLVM_REL_MINUTE] = "minute",
    [TSLLVM_REL_HOUR] = "hour",       [TSLLVM_REL_DAY] = "day",
    [TSLLVM_REL_WEEK] = "week",       [TSLLVM_REL_MONTH] = "month",
    [TSLLVM_REL_QUARTER] = "quarter", [TSLLVM_REL_YEAR] = "year",
};

static int32_t relative_unit(const tsstr *unit) {
  for (int32_t i = 0; i < TSLLVM_REL_UNIT_COUNT; ++i) {
    size_t len = strlen(relative_units[i]);
    if (unit->len != len && (unit->len != len + 1 || unit->units[len] != 's'))
      continue;
    size_t j = 0;
    while (j < len && unit->units[j] == (uint8_t)relative_units[i][j])
      ++j;
    if (j == len)
      return i;
  }
  return -1;
}

static bool relative_arguments(tsv value, tsv unit, bool parts, double *time,
                               int32_t *kind) {
  tsv numeric = tsllvm_rt_unary_plus(value);
  if (numeric == TSV_EXCEPTION)
    return false;
  tsstr *unit_name = to_string(unit);
  if (!unit_name)
    return false;
  *time = to_d(numeric);
  if (!isfinite(*time)) {
    range_error(parts ? "Value need to be finite number for "
                        "Intl.RelativeTimeFormat.prototype.formatToParts()"
                      : "Value need to be finite number for "
                        "Intl.RelativeTimeFormat.prototype.format()");
    return false;
  }
  *kind = relative_unit(unit_name);
  if (*kind < 0) {
    tsstr *prefix =
        ascii(parts ? "Invalid unit argument for "
                      "Intl.RelativeTimeFormat.prototype.formatToParts() '"
                    : "Invalid unit argument for "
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
  if (!relative_arguments(value, unit, false, &time, &kind))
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
  if (!relative_arguments(value, unit, false, &time, &kind))
    return TSV_EXCEPTION;
  char *tag = copy_intl_locale(locale);
  if (!tag)
    return range_error("ICU error");
  int32_t length = 0;
  uint16_t *units = format(tag, time, kind, (int32_t)to_d(options), &length);
  free(tag);
  return relative_string(units, length);
}

typedef struct {
  tsv array;
  tsv unit;
} relative_parts_result;

static int32_t append_relative_part(void *opaque, int32_t part,
                                    const uint16_t *units, int32_t length) {
  static const char *const names[] = {
      [TSLLVM_REL_PART_LITERAL] = "literal",
      [TSLLVM_REL_PART_INTEGER] = "integer",
      [TSLLVM_REL_PART_GROUP] = "group",
      [TSLLVM_REL_PART_DECIMAL] = "decimal",
      [TSLLVM_REL_PART_FRACTION] = "fraction",
  };
  if ((uint32_t)length > TSLLVM_MAX_STRING_LENGTH) {
    range_error("Invalid string length");
    return 0;
  }
  relative_parts_result *result = opaque;
  tsv object = tsllvm_rt_object_new();
  tsstr *text = str_alloc((uint32_t)length);
  memcpy(text->units, units, (size_t)length * sizeof *units);
  define(as_object(object), ascii("type"), from_str(ascii(names[part])),
         DATA_PROPERTY);
  define(as_object(object), ascii("value"), from_str(text), DATA_PROPERTY);
  if (part != TSLLVM_REL_PART_LITERAL)
    define(as_object(object), ascii("unit"), result->unit, DATA_PROPERTY);
  return tsllvm_rt_array_append(result->array, object) != TSV_EXCEPTION;
}

static tsv relative_parts(intl_relative_parts_fn fixed,
                          intl_relative_locale_parts_fn format, tsv locale,
                          int32_t options, tsv value, tsv unit) {
  double time;
  int32_t kind;
  if (!relative_arguments(value, unit, true, &time, &kind))
    return TSV_EXCEPTION;
  char *tag = NULL;
  if (format) {
    tag = copy_intl_locale(locale);
    if (!tag)
      return range_error("ICU error");
  }
  relative_parts_result result = {tsllvm_rt_array_new(),
                                  from_str(ascii(relative_units[kind]))};
  int32_t ok =
      fixed ? fixed(time, kind, options, append_relative_part, &result)
            : format(tag, time, kind, options, append_relative_part, &result);
  free(tag);
  if (ok)
    return result.array;
  if (pending_exception == TSV_HOLE)
    type_error("ICU error");
  return TSV_EXCEPTION;
}

tsv tsllvm_rt_intl_relative_parts_en_us(intl_relative_parts_fn format,
                                        int32_t options, tsv value, tsv unit) {
  return relative_parts(format, NULL, TSV_UNDEFINED, options, value, unit);
}

tsv tsllvm_rt_intl_relative_parts_at_locale(
    intl_relative_locale_parts_fn format, tsv locale, tsv options, tsv value,
    tsv unit) {
  return relative_parts(NULL, format, locale, (int32_t)to_d(options), value,
                        unit);
}
