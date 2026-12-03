// Included after the shared locale, Date, and numeric option conversions.
#include "../icu/tsllvm_icu_date_locale.h"
#include "../icu/tsllvm_icu_date_parts.h"
#include "../icu/tsllvm_icu_date_range.h"

typedef char *(*intl_date_locale_config)(const char *const *, size_t,
                                         const char *, const char *, int32_t *,
                                         char **);
typedef uint16_t *(*intl_date_configured_format)(const char *, const char *,
                                                 int32_t, const uint16_t *,
                                                 int32_t, double, int32_t *);

enum { INTL_DATE_ALL, INTL_DATE_DATE, INTL_DATE_TIME, INTL_DATE_FORMAT };

typedef struct {
  tsv fields, zone, flags;
  tsv public_locale;
  bool hour_override;
} intl_date_configuration;

static tsv date_calendar_option(tsv options) {
  tsv value = intl_get_option(options, "calendar");
  if (value == TSV_UNDEFINED || value == TSV_EXCEPTION)
    return value;
  tsstr *name = to_string(value);
  if (!name)
    return TSV_EXCEPTION;
  if (!intl_unicode_type(name)) {
    tsstr *message = str_concat(ascii("Invalid calendar : "), name);
    return message ? throw_boxed_error(RANGE_ERROR, from_str(message))
                   : TSV_EXCEPTION;
  }
  return from_str(name);
}

static int32_t date_read_cycle(tsv options, const char *service) {
  tsv hour12 = intl_get_option(options, "hour12");
  if (hour12 == TSV_EXCEPTION)
    return -1;
  static const char *const cycles[] = {NULL, "h11", "h12", "h23", "h24"};
  int32_t cycle =
      intl_string_option(options, service, "hourCycle", cycles, 5, 0);
  if (cycle < 0 || hour12 == TSV_UNDEFINED)
    return cycle;
  return truthy(hour12) ? TSLLVM_DATE_USE_HOUR12 : TSLLVM_DATE_USE_HOUR24;
}

static bool date_pattern_options(tsv options, const char *service, int32_t mode,
                                 int32_t cycle, intl_date_configuration *out) {
  enum { DATE_FIELDS = 1, TIME_FIELDS = 2 };
  static const char *const widths[] = {"narrow", "long", "short"};
  static const char *const digits[] = {"2-digit", "numeric"};
  static const char *const month[] = {"narrow", "long", "short", "2-digit",
                                      "numeric"};
  static const char *const zone_names[] = {"long",        "short",
                                           "longOffset",  "shortOffset",
                                           "longGeneric", "shortGeneric"};
  static const char hours[] = {[TSLLVM_DATE_H11] = 'K',
                               [TSLLVM_DATE_H12] = 'h',
                               [TSLLVM_DATE_H23] = 'H',
                               [TSLLVM_DATE_H24] = 'k'};
  static const struct {
    const char *key;
    const char *const *values;
    size_t count;
    const char *patterns[5];
    unsigned group;
  } fields[] = {
      {"weekday", widths, 3, {"EEEEE", "EEEE", "EEE"}, DATE_FIELDS},
      {"era", widths, 3, {"GGGGG", "GGGG", "GGG"}, 0},
      {"year", digits, 2, {"yy", "y"}, DATE_FIELDS},
      {"month", month, 5, {"MMMMM", "MMMM", "MMM", "MM", "M"}, DATE_FIELDS},
      {"day", digits, 2, {"dd", "d"}, DATE_FIELDS},
      {"dayPeriod", widths, 3, {"BBBBB", "BBBB", "B"}, TIME_FIELDS},
      {"hour", digits, 2, {NULL, NULL}, TIME_FIELDS},
      {"minute", digits, 2, {"mm", "m"}, TIME_FIELDS},
      {"second", digits, 2, {"ss", "s"}, TIME_FIELDS},
  };
  char skeleton[48];
  size_t length = 0;
  unsigned groups = 0;
  int32_t active_cycle = 0;
  for (size_t i = 0; i < sizeof fields / sizeof *fields; ++i) {
    int value = intl_string_option(options, service, fields[i].key,
                                   fields[i].values, fields[i].count, 5);
    if (value < 0)
      return false;
    if (value == 5)
      continue;
    groups |= fields[i].group;
    const char *pattern = fields[i].patterns[value];
    if (pattern) {
      size_t size = strlen(pattern);
      memcpy(skeleton + length, pattern, size);
      length += size;
    } else {
      skeleton[length++] = hours[cycle];
      if (!value)
        skeleton[length++] = hours[cycle];
      active_cycle = cycle;
    }
  }
  const char fraction_key[] = "fractionalSecondDigits";
  int fractional = intl_digit_option(intl_get_option(options, fraction_key),
                                     fraction_key, 1, 3, 0);
  if (fractional < 0)
    return false;
  if (fractional) {
    groups |= TIME_FIELDS;
    memset(skeleton + length, 'S', (size_t)fractional);
    length += (size_t)fractional;
  }
  int zone =
      intl_string_option(options, service, "timeZoneName", zone_names, 6, 6);
  if (zone < 0)
    return false;
  if (zone < 6) {
    static const char *const patterns[] = {"zzzz", "z",    "OOOO",
                                           "O",    "vvvv", "v"};
    size_t size = strlen(patterns[zone]);
    memcpy(skeleton + length, patterns[zone], size);
    length += size;
  }
  static const char *const matchers[] = {"basic", "best fit"};
  if (intl_string_option(options, service, "formatMatcher", matchers, 2, 1) < 0)
    return false;
  static const char *const styles[] = {NULL, "full", "long", "medium", "short"};
  int date = intl_string_option(options, service, "dateStyle", styles, 5, 0);
  if (date < 0)
    return false;
  int time = intl_string_option(options, service, "timeStyle", styles, 5, 0);
  if (time < 0)
    return false;
  if (date || time) {
    const char *error =
        length                           ? "Invalid option : option"
        : time && mode == INTL_DATE_DATE ? "Invalid option : timeStyle"
        : date && mode == INTL_DATE_TIME ? "Invalid option : dateStyle"
                                         : NULL;
    if (error) {
      type_error(error);
      return false;
    }
    active_cycle = time ? cycle : 0;
  } else {
    unsigned required = mode == INTL_DATE_DATE   ? DATE_FIELDS
                        : mode == INTL_DATE_TIME ? TIME_FIELDS
                                                 : DATE_FIELDS | TIME_FIELDS;
    if (!(groups & required)) {
      if (mode != INTL_DATE_TIME) {
        memcpy(skeleton + length, "yMd", 3);
        length += 3;
      }
      if (mode == INTL_DATE_TIME || mode == INTL_DATE_ALL) {
        skeleton[length++] = hours[cycle];
        skeleton[length++] = 'm';
        skeleton[length++] = 's';
      }
    }
  }
  out->fields = from_str(str_from_ascii(skeleton, length));
  out->flags = from_d(date | (time << 3) | (active_cycle << 6));
  return true;
}

static tsv configure_intl_date(intl_canonicalizer canonicalize,
                               intl_date_locale_config resolve,
                               intl_date_zone_fn zone_resolver,
                               intl_date_prepare_fn prime, tsv locales,
                               tsv input, const char *service, int32_t mode,
                               bool retain_public,
                               intl_date_configuration *out) {
  intl_locale_list list = {0};
  if (!gather_locales(canonicalize, locales, &list)) {
    free_locale_list(&list);
    return TSV_EXCEPTION;
  }
  tsv options = intl_coerce_options(input, service);
  tsv calendar = TSV_EXCEPTION, numbering = TSV_EXCEPTION;
  int32_t cycle = -1;
  if (options != TSV_EXCEPTION &&
      intl_validate_locale_matcher(options, service))
    calendar = date_calendar_option(options);
  if (calendar != TSV_EXCEPTION)
    numbering = options == TSV_UNDEFINED ? TSV_UNDEFINED
                                         : intl_read_numbering_system(options);
  if (numbering != TSV_EXCEPTION)
    cycle = date_read_cycle(options, service);
  if (cycle < 0) {
    free_locale_list(&list);
    return TSV_EXCEPTION;
  }
  char *calendar_name =
      calendar == TSV_UNDEFINED ? NULL : copy_intl_locale(calendar);
  char *numbering_name =
      numbering == TSV_UNDEFINED ? NULL : copy_intl_locale(numbering);
  char *locale = NULL;
  char *public_locale = NULL;
  out->hour_override = cycle != 0;
  if ((calendar_name || calendar == TSV_UNDEFINED) &&
      (numbering_name || numbering == TSV_UNDEFINED)) {
    locale =
        resolve((const char *const *)list.tags, list.count, calendar_name,
                numbering_name, &cycle, retain_public ? &public_locale : NULL);
  }
  free_locale_list(&list);
  free(calendar_name);
  free(numbering_name);
  if (!locale)
    return range_error("ICU error");
  tsv tag = from_str(str_from_ascii(locale, strlen(locale)));
  free(locale);
  if (public_locale) {
    out->public_locale =
        from_str(str_from_ascii(public_locale, strlen(public_locale)));
    free(public_locale);
  }
  tsv zone = intl_get_option(options, "timeZone");
  if (zone == TSV_EXCEPTION)
    return zone;
  if (zone == TSV_UNDEFINED) {
    if (!prime())
      return range_error("ICU error");
    out->zone = zone;
  } else {
    tsstr *name = to_string(zone);
    if (!name)
      return TSV_EXCEPTION;
    out->zone = resolve_intl_date_zone(zone_resolver, name, zone);
    if (out->zone == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
  return date_pattern_options(options, service, mode, cycle, out)
             ? tag
             : TSV_EXCEPTION;
}

tsv tsllvm_rt_intl_date_configure(intl_canonicalizer canonicalize,
                                  intl_date_locale_config resolve,
                                  intl_date_zone_fn zone_resolver,
                                  intl_date_prepare_fn prime, tsv locales,
                                  tsv options, tsv *fields, tsv *zone,
                                  tsv *flags) {
  intl_date_configuration configuration;
  tsv locale = configure_intl_date(canonicalize, resolve, zone_resolver, prime,
                                   locales, options, "Intl.DateTimeFormat",
                                   INTL_DATE_FORMAT, false, &configuration);
  if (locale != TSV_EXCEPTION) {
    *fields = configuration.fields;
    *zone = configuration.zone;
    *flags = configuration.flags;
  }
  return locale;
}

tsv tsllvm_rt_intl_date_configured(intl_date_configured_format format,
                                   tsv locale, tsv fields, tsv zone, tsv flags,
                                   tsv value) {
  tsv time = intl_date_format_time(value);
  if (time == TSV_EXCEPTION)
    return time;
  char *tag = copy_intl_locale(locale);
  char *pattern = copy_intl_locale(fields);
  int32_t length = 0;
  int32_t zone_length;
  const uint16_t *id = date_zone_units(zone, 0, &zone_length);
  uint16_t *units = tag && pattern
                        ? format(tag, pattern, (int32_t)to_d(flags), id,
                                 zone_length, to_d(time), &length)
                        : NULL;
  free(tag);
  free(pattern);
  return intl_format_result(units, length);
}

tsv tsllvm_rt_intl_date_parts_configured(tsllvm_icu_date_parts_fn format,
                                         tsv locale, tsv fields, tsv zone,
                                         tsv flags, tsv value) {
  tsv time = intl_date_format_time(value);
  if (time == TSV_EXCEPTION)
    return time;
  char *tag = copy_intl_locale(locale);
  char *pattern = copy_intl_locale(fields);
  int32_t zone_length;
  const uint16_t *id = date_zone_units(zone, 0, &zone_length);
  tsv parts = tsllvm_rt_array_new();
  bool ok = tag && pattern &&
            format(tag, pattern, (int32_t)to_d(flags), id, zone_length,
                   to_d(time), intl_append_utf16_part, &parts);
  free(tag);
  free(pattern);
  if (ok)
    return parts;
  if (pending_exception == TSV_HOLE)
    type_error("ICU error");
  return TSV_EXCEPTION;
}

tsv tsllvm_rt_intl_date_range(tsllvm_icu_date_range_fn format, tsv locale,
                              tsv fields, tsv zone, tsv flags, tsv start,
                              tsv end, int32_t parts) {
  if (start == TSV_UNDEFINED || end == TSV_UNDEFINED)
    return type_error("Invalid time value");
  tsv first = tsllvm_rt_unary_plus(start);
  if (first == TSV_EXCEPTION)
    return first;
  tsv second = tsllvm_rt_unary_plus(end);
  if (second == TSV_EXCEPTION)
    return second;
  double start_time = date_clip(to_d(first)),
         end_time = date_clip(to_d(second));
  if (isnan(start_time) || isnan(end_time))
    return range_error("Invalid time value");
  char *tag = copy_intl_locale(locale);
  char *pattern = copy_intl_locale(fields);
  int32_t zone_length;
  const uint16_t *id = date_zone_units(zone, 0, &zone_length);
  tsv result = parts ? tsllvm_rt_array_new() : TSV_UNDEFINED;
  bool ok =
      tag && pattern &&
      format(tag, pattern, (int32_t)to_d(flags), id, zone_length, start_time,
             end_time, parts,
             parts ? intl_append_utf16_part : intl_copy_utf16_result, &result);
  free(tag);
  free(pattern);
  if (ok)
    return result;
  if (pending_exception == TSV_HOLE)
    type_error("ICU error");
  return TSV_EXCEPTION;
}

tsv tsllvm_rt_intl_date_method_options(intl_canonicalizer canonicalize,
                                       intl_date_locale_config resolve,
                                       intl_date_zone_fn zone_resolver,
                                       intl_date_prepare_fn prime,
                                       intl_date_configured_format format,
                                       tsv receiver, tsv locales, tsv options,
                                       int32_t mode) {
  static const char *const services[] = {"Date.prototype.toLocaleString",
                                         "Date.prototype.toLocaleDateString",
                                         "Date.prototype.toLocaleTimeString"};
  tsdate *date = date_require(receiver, NULL);
  if (!date)
    return TSV_EXCEPTION;
  double instant = date->value;
  if (isnan(instant))
    return from_str(date_invalid());
  intl_date_configuration configuration;
  tsv locale =
      configure_intl_date(canonicalize, resolve, zone_resolver, prime, locales,
                          options, services[mode], mode, false, &configuration);
  if (locale == TSV_EXCEPTION)
    return locale;
  return tsllvm_rt_intl_date_configured(format, locale, configuration.fields,
                                        configuration.zone, configuration.flags,
                                        from_d(instant));
}

static struct {
  intl_canonicalizer canonicalize;
  intl_date_locale_config resolve;
  intl_date_zone_fn zone;
  intl_date_prepare_fn prime;
  intl_date_configured_format format;
} date_locale_provider;

void tsllvm_rt_intl_install_date_locale_provider(
    intl_canonicalizer canonicalize, intl_date_locale_config resolve,
    intl_date_zone_fn zone, intl_date_prepare_fn prime,
    intl_date_configured_format format) {
  date_locale_provider.canonicalize = canonicalize;
  date_locale_provider.resolve = resolve;
  date_locale_provider.zone = zone;
  date_locale_provider.prime = prime;
  date_locale_provider.format = format;
}

static tsv date_locale_builtin(tsv receiver, const tsv *args, uint64_t count,
                               int32_t mode, const char *name) {
  if (!is_date(receiver)) {
    tsstr *description = intl_value_description(receiver);
    return description
               ? PROPERTY_ERROR(ascii("Method Date.prototype."), ascii(name),
                                ascii(" called on incompatible receiver "),
                                description)
               : TSV_EXCEPTION;
  }
  if (isnan(((tsdate *)as_object(receiver))->value))
    return from_str(date_invalid());
  if (!date_locale_provider.format)
    return PROPERTY_ERROR(ascii("Date.prototype."), ascii(name),
                          ascii(" requires Intl"));
  return tsllvm_rt_intl_date_method_options(
      date_locale_provider.canonicalize, date_locale_provider.resolve,
      date_locale_provider.zone, date_locale_provider.prime,
      date_locale_provider.format, receiver, tsllvm_rt_arg(args, count, 0),
      tsllvm_rt_arg(args, count, 1), mode);
}
