// Included by tsllvm_rt.c after the Date runtime.
#include "tsllvm_icu_timezone.h"

typedef int32_t (*intl_date_prepare_fn)(void);
typedef uint16_t *(*intl_date_format_fn)(double, int32_t *);
typedef uint16_t *(*intl_date_locale_format_fn)(const char *, double,
                                                int32_t *);
typedef uint16_t *(*intl_date_locale_method_fn)(const char *, double, int32_t,
                                                int32_t *);
typedef uint16_t *(*intl_date_method_fn)(double, int32_t, int32_t *);
typedef int32_t (*intl_date_zone_fn)(const uint16_t *, uint32_t, uint16_t *);
typedef uint16_t *(*intl_date_skeleton_fn)(const char *, const uint16_t *,
                                           int32_t, double, int32_t *);
typedef uint16_t *(*intl_date_styles_fn)(int32_t, const uint16_t *, int32_t,
                                         double, int32_t *);

static tsv intl_date_string(uint16_t *units, int32_t length) {
  if (!units)
    return range_error("ICU error");
  tsstr *result = str_alloc((uint32_t)length);
  memcpy(result->units, units, (size_t)length * sizeof(*units));
  free(units);
  return from_str(result);
}

tsv tsllvm_rt_intl_date_prepare(intl_date_prepare_fn prepare) {
  return prepare() ? TSV_UNDEFINED : range_error("ICU error");
}

static tsv resolve_intl_date_zone(intl_date_zone_fn resolve, tsstr *text,
                                  tsv original) {
  uint16_t zone[TSLLVM_DATE_ZONE_CAPACITY];
  int32_t length = resolve(text->units, text->len, zone);
  if (length < 0)
    return range_error("ICU error");
  if (!length) {
    tsstr *value = intl_value_description(original);
    tsstr *message =
        value ? str_concat(ascii("Invalid time zone specified: "), value)
              : NULL;
    return message ? throw_boxed_error(RANGE_ERROR, from_str(message))
                   : TSV_EXCEPTION;
  }
  tsstr *result = str_alloc((uint32_t)length);
  memcpy(result->units, zone, (size_t)length * sizeof *zone);
  return from_str(result);
}

tsv tsllvm_rt_intl_date_zone(intl_date_zone_fn resolve, tsv name) {
  return resolve_intl_date_zone(resolve, as_str(name), name);
}

static const uint16_t *date_zone_units(tsv zone, int32_t utc, int32_t *length) {
  if (zone != TSV_UNDEFINED) {
    tsstr *text = as_str(zone);
    *length = (int32_t)text->len;
    return text->units;
  }
  *length = utc ? 3 : 0;
  return utc ? u"UTC" : NULL;
}

static tsv intl_date_format_time(tsv value) {
  double time;
  if (value == TSV_UNDEFINED) {
    time = date_now_value();
  } else {
    tsv numeric = tsllvm_rt_unary_plus(value);
    if (numeric == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    time = to_d(numeric);
  }
  time = date_clip(time);
  return isnan(time) ? range_error("Invalid time value") : from_d(time);
}

tsv tsllvm_rt_intl_date_en_us(intl_date_format_fn format, tsv value) {
  tsv time = intl_date_format_time(value);
  if (time == TSV_EXCEPTION)
    return time;
  int32_t length = 0;
  uint16_t *units = format(to_d(time), &length);
  return intl_date_string(units, length);
}

tsv tsllvm_rt_intl_date_at_locale(intl_date_locale_format_fn format, tsv locale,
                                  tsv value) {
  tsv time = intl_date_format_time(value);
  if (time == TSV_EXCEPTION)
    return time;
  char *tag = copy_intl_locale(locale);
  if (!tag)
    return range_error("ICU error");
  int32_t length = 0;
  uint16_t *units = format(tag, to_d(time), &length);
  free(tag);
  return intl_date_string(units, length);
}

tsv tsllvm_rt_intl_date_with_skeleton_en_us(intl_date_skeleton_fn format,
                                            const char *fields, int32_t utc,
                                            tsv zone, tsv value) {
  tsv time = intl_date_format_time(value);
  if (time == TSV_EXCEPTION)
    return time;
  int32_t length = 0;
  int32_t zone_length;
  const uint16_t *id = date_zone_units(zone, utc, &zone_length);
  uint16_t *units = format(fields, id, zone_length, to_d(time), &length);
  return intl_date_string(units, length);
}

tsv tsllvm_rt_intl_date_with_styles_en_us(intl_date_styles_fn format,
                                          int32_t styles, int32_t utc, tsv zone,
                                          tsv value) {
  tsv time = intl_date_format_time(value);
  if (time == TSV_EXCEPTION)
    return time;
  int32_t length = 0;
  int32_t zone_length;
  const uint16_t *id = date_zone_units(zone, utc, &zone_length);
  uint16_t *units = format(styles, id, zone_length, to_d(time), &length);
  return intl_date_string(units, length);
}

static tsv date_method_format_time(intl_date_zone_fn resolve, tsv receiver,
                                   tsv *zone) {
  tsdate *date = date_require(receiver, NULL);
  if (!date)
    return TSV_EXCEPTION;
  double time = date->value;
  if (isnan(time))
    return from_str(date_invalid());
  if (resolve) {
    *zone = tsllvm_rt_intl_date_zone(resolve, *zone);
    if (*zone == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
  return from_d(time);
}

tsv tsllvm_rt_intl_date_method_with_skeleton_en_us(intl_date_skeleton_fn format,
                                                   const char *fields,
                                                   int32_t utc, tsv zone,
                                                   tsv receiver,
                                                   intl_date_zone_fn resolve) {
  tsv time = date_method_format_time(resolve, receiver, &zone);
  if (!is_num(time))
    return time;
  return tsllvm_rt_intl_date_with_skeleton_en_us(format, fields, utc, zone,
                                                 time);
}

tsv tsllvm_rt_intl_date_method_with_styles_en_us(intl_date_styles_fn format,
                                                 int32_t styles, int32_t utc,
                                                 tsv zone, tsv receiver,
                                                 intl_date_zone_fn resolve) {
  tsv time = date_method_format_time(resolve, receiver, &zone);
  if (!is_num(time))
    return time;
  return tsllvm_rt_intl_date_with_styles_en_us(format, styles, utc, zone, time);
}

tsv tsllvm_rt_intl_date_method_en_us(intl_date_method_fn format, tsv receiver,
                                     int32_t mode) {
  tsdate *date = date_require(receiver, NULL);
  if (!date)
    return TSV_EXCEPTION;
  if (isnan(date->value))
    return from_str(date_invalid());

  int32_t length = 0;
  uint16_t *units = format(date->value, mode, &length);
  return intl_date_string(units, length);
}

tsv tsllvm_rt_intl_date_method_at_locale(intl_canonicalizer canonicalize,
                                         intl_locale_resolver resolve,
                                         intl_date_locale_method_fn format,
                                         tsv receiver, tsv locales,
                                         int32_t mode) {
  tsdate *date = date_require(receiver, NULL);
  if (!date)
    return TSV_EXCEPTION;
  double time = date->value;
  if (isnan(time))
    return from_str(date_invalid());

  tsv locale = tsllvm_rt_intl_resolve_locale(canonicalize, resolve, locales);
  if (locale == TSV_EXCEPTION)
    return locale;
  char *tag = copy_intl_locale(locale);
  if (!tag)
    return range_error("ICU error");
  int32_t length = 0;
  uint16_t *units = format(tag, time, mode, &length);
  free(tag);
  return intl_date_string(units, length);
}
