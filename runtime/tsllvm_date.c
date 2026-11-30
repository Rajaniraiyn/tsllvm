// Date objects use ordinary properties plus one branded [[DateValue]] slot.
#include <time.h>

typedef struct {
  tsobject object;
  double value;
} tsdate;

enum {
  DATE_YEAR,
  DATE_MONTH,
  DATE_DAY,
  DATE_HOUR,
  DATE_MINUTE,
  DATE_SECOND,
  DATE_MILLISECOND,
  DATE_FIELDS = DATE_MILLISECOND + 1,
  DATE_WEEKDAY = DATE_FIELDS
};

#define DATE_DAY_MS INT64_C(86400000)
#define DATE_MAX_MS INT64_C(8640000000000000)

STATIC_STR(date_iso_key, "toISOString")
STATIC_STR(date_invalid, "Invalid Date")

static double date_clip(double time) {
  return fabs(time) <= DATE_MAX_MS ? trunc(time) + 0.0 : NAN;
}

static int64_t date_floor_div(int64_t n, int64_t d) {
  return n / d - (n % d < 0);
}

static int64_t date_mod(int64_t n, int64_t d) {
  int64_t r = n % d;
  return r < 0 ? r + d : r;
}

// Count from March 1 so the leap day ends the year. Every 400-year era
// has exactly 146097 days. 719468 is the epoch's day in this numbering.
static int64_t date_civil_day(int64_t year, int64_t month, int64_t day) {
  year -= month < 2;
  int64_t era = date_floor_div(year, 400);
  int64_t y = year - era * 400;
  int64_t m = month + (month < 2 ? 10 : -2);
  return era * 146097 + 365 * y + y / 4 - y / 100 + (153 * m + 2) / 5 + day -
         1 - 719468;
}

static void date_split(int64_t time, int fields[DATE_FIELDS + 1]) {
  int64_t day = date_floor_div(time, DATE_DAY_MS);
  int ms = date_mod(time, DATE_DAY_MS);
  fields[DATE_MILLISECOND] = ms % 1000;
  fields[DATE_SECOND] = ms / 1000 % 60;
  fields[DATE_MINUTE] = ms / 60000 % 60;
  fields[DATE_HOUR] = ms / 3600000;

  int64_t era = date_floor_div(day + 719468, 146097);
  int d = day + 719468 - era * 146097;
  int y = (d - d / 1460 + d / 36524 - d / 146096) / 365;
  int days = d - (365 * y + y / 4 - y / 100);
  int m = (5 * days + 2) / 153;
  fields[DATE_DAY] = days - (153 * m + 2) / 5 + 1;
  fields[DATE_MONTH] = m + (m < 10 ? 2 : -10);
  fields[DATE_YEAR] = era * 400 + y + (m >= 10);
  fields[DATE_WEEKDAY] = date_mod(day + 4, 7);
}

// V8 bounds the year and month before MakeDay. Within those bounds the
// civil calendar computation is exact. MakeDay, MakeTime and MakeDate
// then combine Number operands in the order required by ECMA-262.
static double date_make(const double *f) {
  for (unsigned i = 0; i < DATE_FIELDS; i++)
    if (!isfinite(f[i]))
      return NAN;
  if (fabs(f[DATE_YEAR]) > 1000000 || fabs(f[DATE_MONTH]) > 10000000)
    return NAN;
  int64_t month = (int64_t)f[DATE_MONTH];
  int64_t year = (int64_t)f[DATE_YEAR] + date_floor_div(month, 12);
  double day =
      (date_civil_day(year, date_mod(month, 12), 1) - 1) + trunc(f[DATE_DAY]);
  double time = trunc(f[DATE_HOUR]) * 3600000 + trunc(f[DATE_MINUTE]) * 60000 +
                trunc(f[DATE_SECOND]) * 1000 + trunc(f[DATE_MILLISECOND]);
  return day * DATE_DAY_MS + time;
}

static struct tm date_local_info(int64_t time) {
  static _Thread_local bool system_zone_loaded;
  bool explicit_zone = getenv("TZ") != NULL;
  // Keep the system zone until an explicit TZ is supplied or removed.
  if (!system_zone_loaded || explicit_zone)
    tzset();
  system_zone_loaded = !explicit_zone;
  time_t sec = date_floor_div(time, 1000);
  struct tm local = {0};
  localtime_r(&sec, &local);
  return local;
}

static int64_t date_local_offset(int64_t time) {
  // Cache exact instants so no assumption about transition spacing is needed.
  enum { CACHE_BITS = 8 };
  typedef struct {
    int64_t second, offset;
    bool valid;
  } date_offset_entry;
  static _Thread_local date_offset_entry cache[1U << CACHE_BITS];
  static _Thread_local char *time_zone;

  const char *zone = getenv("TZ");
  if (zone ? !time_zone || strcmp(zone, time_zone) : time_zone != NULL) {
    free(time_zone);
    time_zone = NULL;
    if (zone) {
      size_t size = strlen(zone) + 1;
      time_zone = xrealloc(NULL, size);
      memcpy(time_zone, zone, size);
    }
    memset(cache, 0, sizeof cache);
  }
  int64_t second = date_floor_div(time, 1000);
  uint64_t hash = (uint64_t)second * UINT64_C(11400714819323198485);
  date_offset_entry *entry = &cache[hash >> (64 - CACHE_BITS)];
  if (!entry->valid || entry->second != second)
    *entry = (date_offset_entry){
        second, date_local_info(time).tm_gmtoff * INT64_C(1000), true};
  return entry->offset;
}

// Resolve ambiguous wall times to the earlier instant. For a skipped wall
// time use the offset before the jump, advancing by the size of the gap.
// Trying offsets from either side also handles non-hour and date-line jumps.
static double date_to_utc(double time) {
  if (!(fabs(time) <= DATE_MAX_MS + 2 * DATE_DAY_MS))
    return NAN;
  int64_t wall = time;
  int64_t before = date_local_offset(wall - 2 * DATE_DAY_MS);
  int64_t after = date_local_offset(wall + 2 * DATE_DAY_MS);
  int64_t prior = wall - before;
  int64_t later = wall - after;
  if (before == after)
    return prior;
  bool prior_matches = date_local_offset(prior) == before;
  if (date_local_offset(later) == after && (!prior_matches || later < prior))
    return later;
  return prior;
}

static double date_now_value(void) {
  struct timespec now;
  return clock_gettime(CLOCK_REALTIME, &now) == 0
             ? (double)now.tv_sec * 1000 + now.tv_nsec / 1000000
             : NAN;
}

static tsv date_now(tsv self, tsv receiver, const tsv *args, uint64_t n,
                    NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)n;
  return from_d(date_now_value());
}

static bool date_read_digits(const uint16_t **p, const uint16_t *end,
                             unsigned count, int *result) {
  if (end - *p < (ptrdiff_t)count)
    return false;
  int value = 0;
  for (unsigned i = 0; i < count; i++) {
    unsigned digit = (unsigned)(*p)[i] - '0';
    if (digit > 9)
      return false;
    value = value * 10 + digit;
  }
  *p += count;
  *result = value;
  return true;
}

static bool date_take(const uint16_t **p, const uint16_t *end, uint16_t ch) {
  if (*p == end || **p != ch)
    return false;
  ++*p;
  return true;
}

static bool date_parse_clock(const uint16_t **p, const uint16_t *end,
                             double *f) {
  int hour, minute, second = 0, ms = 0;
  if (!date_read_digits(p, end, 2, &hour) || hour > 24 ||
      !date_take(p, end, ':') || !date_read_digits(p, end, 2, &minute) ||
      minute > 59)
    return false;
  if (date_take(p, end, ':')) {
    if (!date_read_digits(p, end, 2, &second) || second > 59)
      return false;
    if (date_take(p, end, '.')) {
      int digit;
      unsigned count = 0;
      bool nonzero = false;
      while (date_read_digits(p, end, 1, &digit)) {
        if (count < 3)
          ms = ms * 10 + digit;
        nonzero |= digit != 0;
        count++;
      }
      if (!count || (hour == 24 && nonzero))
        return false;
      for (; count < 3; count++)
        ms *= 10;
    }
  }
  if (hour == 24 && (minute || second))
    return false;
  f[DATE_HOUR] = hour;
  f[DATE_MINUTE] = minute;
  f[DATE_SECOND] = second;
  f[DATE_MILLISECOND] = ms;
  return true;
}

static bool date_parse_offset(const uint16_t **p, const uint16_t *end,
                              int *offset) {
  if (date_take(p, end, 'Z') || date_take(p, end, 'z')) {
    *offset = 0;
    return true;
  }
  int sign = date_take(p, end, '-') ? -1 : 1;
  if (sign == 1 && !date_take(p, end, '+'))
    return false;
  int h, m;
  if (!date_read_digits(p, end, 2, &h) || h > 23)
    return false;
  date_take(p, end, ':');
  if (!date_read_digits(p, end, 2, &m) || m > 59)
    return false;
  *offset = sign * (h * 60 + m);
  return true;
}

static double date_parse_iso(const uint16_t *p, const uint16_t *end,
                             bool *matched) {
  *matched = false;
  bool negative = date_take(&p, end, '-');
  bool extended = negative || date_take(&p, end, '+');
  int year, month = 1, day = 1;
  if (!date_read_digits(&p, end, extended ? 6 : 4, &year) ||
      (negative && year == 0))
    return NAN;
  if (date_take(&p, end, '-')) {
    if (!date_read_digits(&p, end, 2, &month) || month < 1 || month > 12)
      return NAN;
    if (date_take(&p, end, '-') &&
        (!date_read_digits(&p, end, 2, &day) || day < 1 || day > 31))
      return NAN;
  }
  double fields[DATE_FIELDS] = {negative ? -year : year, month - 1, day};
  if (p == end) {
    *matched = true;
    return date_clip(date_make(fields));
  }
  if (!date_take(&p, end, 'T') && !date_take(&p, end, 't'))
    return NAN;
  *matched = true;
  if (!date_parse_clock(&p, end, fields))
    return NAN;
  double time = date_make(fields);
  if (p == end)
    return date_clip(date_to_utc(time));
  int offset;
  return date_parse_offset(&p, end, &offset) && p == end
             ? date_clip(time - offset * 60000)
             : NAN;
}

static double date_parse_text(const tsstr *text);

static tsv date_parse(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsstr *text = to_string(tsllvm_rt_arg(args, n, 0));
  return text ? from_d(date_parse_text(text)) : TSV_EXCEPTION;
}

static bool date_convert(const tsv *args, uint64_t count, unsigned first,
                         unsigned limit, double *fields) {
  for (unsigned i = first; i < limit && (i == first || i - first < count);
       i++) {
    tsv number = tsllvm_rt_unary_plus(tsllvm_rt_arg(args, count, i - first));
    if (number == TSV_EXCEPTION)
      return false;
    fields[i] = to_d(number);
  }
  return true;
}

static double date_full_year(double year) {
  double integer = trunc(year);
  return integer >= 0 && integer <= 99 ? 1900 + integer : year;
}

static tsv date_utc(tsv self, tsv receiver, const tsv *args, uint64_t n,
                    NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  double fields[DATE_FIELDS] = {0, 0, 1};
  if (!date_convert(args, n, DATE_YEAR, DATE_FIELDS, fields))
    return TSV_EXCEPTION;
  fields[DATE_YEAR] = date_full_year(fields[DATE_YEAR]);
  return from_d(date_clip(date_make(fields)));
}

static tsv date_construct(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          NATIVE_NEW_TARGET) {
  (void)receiver;
  double time;
  if (!n) {
    time = date_now_value();
  } else if (n == 1) {
    tsv value = args[0];
    if (is_date(value)) {
      time = ((tsdate *)as_object(value))->value;
    } else {
      value = to_primitive(value);
      if (value == TSV_EXCEPTION)
        return value;
      if (is_str(value)) {
        time = date_parse_text(as_str(value));
      } else {
        tsv number = tsllvm_rt_unary_plus(value);
        if (number == TSV_EXCEPTION)
          return number;
        time = to_d(number);
      }
    }
  } else {
    double fields[DATE_FIELDS] = {0, 0, 1};
    if (!date_convert(args, n, DATE_YEAR, DATE_FIELDS, fields))
      return TSV_EXCEPTION;
    fields[DATE_YEAR] = date_full_year(fields[DATE_YEAR]);
    time = date_to_utc(date_make(fields));
  }
  tsv prototype = builtin_DatePrototype;
  if (new_target != self) {
    prototype = CONSTRUCTOR_PROTOTYPE(new_target, builtin_DatePrototype);
    if (prototype == TSV_EXCEPTION)
      return prototype;
  }
  tsdate *date = heap_alloc_layout(sizeof *date, HEAP_OBJECT);
  *date = (tsdate){.object = {.header = {0, 0, TSV_HEAP_DATE},
                              .properties = {.prototype = prototype}},
                   .value = date_clip(time)};
  tsv result = (uintptr_t)date;
#if !TSV_USE_JSC
  result |= TSV_NANBOX_OBJECT;
#endif
  return result;
}

static tsv date_receiver_error(tsv receiver, const char *method) {
  return PROPERTY_ERROR(ascii("Method Date.prototype"), ascii(method),
                        ascii(" called on incompatible receiver "),
                        diagnostic_value(receiver));
}

static tsdate *date_require(tsv receiver, const char *method) {
  if (is_date(receiver))
    return (tsdate *)as_object(receiver);
  if (method)
    date_receiver_error(receiver, method);
  else
    type_error("this is not a Date object.");
  return NULL;
}

static tsv date_field(tsv receiver, unsigned field, bool local) {
  tsdate *date = date_require(receiver, NULL);
  if (!date)
    return TSV_EXCEPTION;
  if (isnan(date->value))
    return from_d(NAN);
  int64_t time = date->value;
  if (local)
    time += date_local_offset(time);
  int fields[DATE_FIELDS + 1];
  date_split(time, fields);
  return from_d(fields[field]);
}

#define DATE_GETTER(name, field, local)                                        \
  static tsv date_##name(tsv self, tsv receiver, const tsv *args, uint64_t n,  \
                         NATIVE_NEW_TARGET) {                                  \
    (void)self;                                                                \
    (void)args;                                                                \
    (void)n;                                                                   \
    return date_field(receiver, field, local);                                 \
  }
DATE_GETTER(getFullYear, DATE_YEAR, true)
DATE_GETTER(getUTCFullYear, DATE_YEAR, false)
DATE_GETTER(getMonth, DATE_MONTH, true)
DATE_GETTER(getUTCMonth, DATE_MONTH, false)
DATE_GETTER(getDate, DATE_DAY, true)
DATE_GETTER(getUTCDate, DATE_DAY, false)
DATE_GETTER(getDay, DATE_WEEKDAY, true)
DATE_GETTER(getUTCDay, DATE_WEEKDAY, false)
DATE_GETTER(getHours, DATE_HOUR, true)
DATE_GETTER(getUTCHours, DATE_HOUR, false)
DATE_GETTER(getMinutes, DATE_MINUTE, true)
DATE_GETTER(getUTCMinutes, DATE_MINUTE, false)
DATE_GETTER(getSeconds, DATE_SECOND, true)
DATE_GETTER(getUTCSeconds, DATE_SECOND, false)
DATE_GETTER(getMilliseconds, DATE_MILLISECOND, true)
DATE_GETTER(getUTCMilliseconds, DATE_MILLISECOND, false)
#undef DATE_GETTER

static tsv date_getYear(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)n;
  if (!is_date(receiver))
    return date_receiver_error(receiver, ".getYear");
  tsv year = date_field(receiver, DATE_YEAR, true);
  return year == TSV_EXCEPTION ? year : from_d(to_d(year) - 1900);
}

static tsv date_getTimezoneOffset(tsv self, tsv receiver, const tsv *args,
                                  uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)n;
  tsdate *date = date_require(receiver, NULL);
  if (!date)
    return TSV_EXCEPTION;
  return from_d(isnan(date->value)
                    ? NAN
                    : (double)(-date_local_offset(date->value) / 60000));
}

static tsv date_getTime(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)n;
  tsdate *date = date_require(receiver, NULL);
  return date ? from_d(date->value) : TSV_EXCEPTION;
}

static tsv date_setTime(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        NATIVE_NEW_TARGET) {
  (void)self;
  tsdate *date = date_require(receiver, ".setTime");
  if (!date)
    return TSV_EXCEPTION;
  tsv number = tsllvm_rt_unary_plus(tsllvm_rt_arg(args, n, 0));
  if (number == TSV_EXCEPTION)
    return number;
  return from_d(date->value = date_clip(to_d(number)));
}

static tsv date_set_fields(tsv receiver, const tsv *args, uint64_t n,
                           unsigned first, unsigned limit, bool local,
                           bool legacy_year, const char *method) {
  tsdate *date = date_require(receiver, method);
  if (!date)
    return TSV_EXCEPTION;
  double saved = date->value;
  int parts[DATE_FIELDS + 1];
  int64_t time = isnan(saved) ? 0 : (int64_t)saved;
  if (local && !isnan(saved))
    time += date_local_offset(time);
  date_split(time, parts);
  double fields[DATE_FIELDS];
  for (unsigned i = 0; i < DATE_FIELDS; i++)
    fields[i] = parts[i];
  if (!date_convert(args, n, first, limit, fields))
    return TSV_EXCEPTION;
  if (isnan(saved) && first != DATE_YEAR)
    return from_d(NAN);
  if (legacy_year)
    fields[DATE_YEAR] = date_full_year(fields[DATE_YEAR]);
  double result = date_make(fields);
  return from_d(date->value = date_clip(local ? date_to_utc(result) : result));
}

#define DATE_SETTER(name, first, last, local, legacy)                          \
  static tsv date_##name(tsv self, tsv receiver, const tsv *args, uint64_t n,  \
                         NATIVE_NEW_TARGET) {                                  \
    (void)self;                                                                \
    return date_set_fields(receiver, args, n, first, last + 1, local, legacy,  \
                           "." #name);                                         \
  }
DATE_SETTER(setFullYear, DATE_YEAR, DATE_DAY, true, false)
DATE_SETTER(setUTCFullYear, DATE_YEAR, DATE_DAY, false, false)
DATE_SETTER(setYear, DATE_YEAR, DATE_YEAR, true, true)
DATE_SETTER(setMonth, DATE_MONTH, DATE_DAY, true, false)
DATE_SETTER(setUTCMonth, DATE_MONTH, DATE_DAY, false, false)
DATE_SETTER(setDate, DATE_DAY, DATE_DAY, true, false)
DATE_SETTER(setUTCDate, DATE_DAY, DATE_DAY, false, false)
DATE_SETTER(setHours, DATE_HOUR, DATE_MILLISECOND, true, false)
DATE_SETTER(setUTCHours, DATE_HOUR, DATE_MILLISECOND, false, false)
DATE_SETTER(setMinutes, DATE_MINUTE, DATE_MILLISECOND, true, false)
DATE_SETTER(setUTCMinutes, DATE_MINUTE, DATE_MILLISECOND, false, false)
DATE_SETTER(setSeconds, DATE_SECOND, DATE_MILLISECOND, true, false)
DATE_SETTER(setUTCSeconds, DATE_SECOND, DATE_MILLISECOND, false, false)
DATE_SETTER(setMilliseconds, DATE_MILLISECOND, DATE_MILLISECOND, true, false)
DATE_SETTER(setUTCMilliseconds, DATE_MILLISECOND, DATE_MILLISECOND, false,
            false)
#undef DATE_SETTER

typedef enum {
  DATE_ISO,
  DATE_UTC,
  DATE_LOCAL,
  DATE_LOCAL_DATE,
  DATE_LOCAL_TIME,
} tsdate_format;

static const char *const date_weekdays[] = {"Sun", "Mon", "Tue", "Wed",
                                            "Thu", "Fri", "Sat"};
static const char *const date_months[] = {"Jan", "Feb", "Mar", "Apr",
                                          "May", "Jun", "Jul", "Aug",
                                          "Sep", "Oct", "Nov", "Dec"};

// V8 uses an equivalent 32-bit epoch for the display name only. The
// numeric fields and offset above use the actual historical host offset.
static int64_t date_zone_name_time(int64_t time) {
  if (time >= 0 && time <= INT64_C(2147483647000))
    return time;
  int fields[DATE_FIELDS + 1];
  date_split(time, fields);
  int year = fields[DATE_YEAR];
  bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
  int jan_weekday = date_mod(date_civil_day(year, 0, 1) + 4, 7);
  int recent = (leap ? 1956 : 1967) + (jan_weekday * 12) % 28;
  int equivalent = 2008 + date_mod(recent - 2008, 28);
  return date_civil_day(equivalent, fields[DATE_MONTH], fields[DATE_DAY]) *
             DATE_DAY_MS +
         date_mod(time, DATE_DAY_MS);
}

static const char *date_zone_name(int64_t time, struct tm local) {
  int64_t label_time = date_zone_name_time(time);
  if (label_time != time)
    local = date_local_info(label_time);
  const char *abbr = local.tm_zone;
  if (!abbr || !*abbr)
    return "";
  // libc exposes the zone abbreviation. Use the corresponding Node en-US
  // display name for the supported host zones.
  if (!strcmp(abbr, "UTC") || !strcmp(abbr, "UCT"))
    return "Coordinated Universal Time";
  if (!strcmp(abbr, "GMT"))
    return "Greenwich Mean Time";
  if (!strcmp(abbr, "PST"))
    return "Pacific Standard Time";
  if (!strcmp(abbr, "PDT"))
    return "Pacific Daylight Time";
  const char *zone = getenv("TZ");
  if (zone && (!strcmp(zone, "Asia/Kolkata") || !strcmp(zone, "Asia/Calcutta")))
    return "India Standard Time";
  if (zone &&
      (!strcmp(zone, "Australia/Lord_Howe") || !strcmp(zone, "Australia/LHI")))
    return local.tm_isdst > 0 ? "Lord Howe Daylight Time"
                              : "Lord Howe Standard Time";
  return abbr;
}

static tsstr *date_format(double value, tsdate_format mode) {
  if (isnan(value))
    return date_invalid();
  int64_t time = value;
  struct tm local = {0};
  if (mode >= DATE_LOCAL) {
    local = date_local_info(time);
    time += local.tm_gmtoff * INT64_C(1000);
  }
  int f[DATE_FIELDS + 1];
  date_split(time, f);
  int year = f[DATE_YEAR], month = f[DATE_MONTH], day = f[DATE_DAY];
  int hour = f[DATE_HOUR], minute = f[DATE_MINUTE], second = f[DATE_SECOND];
  char buf[160], year_text[12];
  if (mode == DATE_ISO && (year < 0 || year > 9999))
    snprintf(year_text, sizeof year_text, "%+07d", year);
  else
    snprintf(year_text, sizeof year_text, year < 0 ? "%05d" : "%04d", year);

  if (mode == DATE_ISO) {
    snprintf(buf, sizeof buf, "%s-%02d-%02dT%02d:%02d:%02d.%03dZ", year_text,
             month + 1, day, hour, minute, second, f[DATE_MILLISECOND]);
  } else if (mode == DATE_UTC) {
    snprintf(buf, sizeof buf, "%s, %02d %s %s %02d:%02d:%02d GMT",
             date_weekdays[f[DATE_WEEKDAY]], day, date_months[month], year_text,
             hour, minute, second);
  } else {
    char date[40], clock[16];
    int offset = local.tm_gmtoff / 60;
    snprintf(date, sizeof date, "%s %s %02d %s", date_weekdays[f[DATE_WEEKDAY]],
             date_months[month], day, year_text);
    snprintf(clock, sizeof clock, "%02d:%02d:%02d", hour, minute, second);
    if (mode == DATE_LOCAL_DATE)
      return str_from_ascii(date, strlen(date));
    snprintf(buf, sizeof buf, "%s%s%s GMT%c%02d%02d (%s)",
             mode == DATE_LOCAL ? date : "", mode == DATE_LOCAL ? " " : "",
             clock, offset < 0 ? '-' : '+', abs(offset) / 60, abs(offset) % 60,
             date_zone_name((int64_t)value, local));
  }
  return str_from_ascii(buf, strlen(buf));
}

static tsv date_format_method(tsv receiver, tsdate_format mode,
                              const char *method) {
  tsdate *date = date_require(receiver, method);
  if (!date)
    return TSV_EXCEPTION;
  if (mode == DATE_ISO && isnan(date->value)) {
    tsllvm_rt_throw_error("RangeError", 10, "Invalid time value", 18);
    return TSV_EXCEPTION;
  }
  return from_str(date_format(date->value, mode));
}

#define DATE_FORMATTER(name, mode)                                             \
  static tsv date_##name(tsv self, tsv receiver, const tsv *args, uint64_t n,  \
                         NATIVE_NEW_TARGET) {                                  \
    (void)self;                                                                \
    (void)args;                                                                \
    (void)n;                                                                   \
    return date_format_method(receiver, mode, "." #name);                      \
  }
DATE_FORMATTER(toISOString, DATE_ISO)
DATE_FORMATTER(toUTCString, DATE_UTC)
DATE_FORMATTER(toString, DATE_LOCAL)
DATE_FORMATTER(toDateString, DATE_LOCAL_DATE)
DATE_FORMATTER(toTimeString, DATE_LOCAL_TIME)
#undef DATE_FORMATTER

#ifndef TSLLVM_CONSOLE_COMPILER
static tsv date_locale_builtin(tsv receiver, const tsv *args, uint64_t count,
                               int32_t mode, const char *name);

#define DATE_LOCALE_FORMATTER(name, mode)                                      \
  static tsv date_##name(tsv self, tsv receiver, const tsv *args, uint64_t n,  \
                         NATIVE_NEW_TARGET) {                                  \
    (void)self;                                                                \
    return date_locale_builtin(receiver, args, n, mode, #name);                \
  }
#else
#define DATE_LOCALE_FORMATTER(name, mode)                                      \
  static tsv date_##name(tsv self, tsv receiver, const tsv *args, uint64_t n,  \
                         NATIVE_NEW_TARGET) {                                  \
    (void)self;                                                                \
    (void)receiver;                                                            \
    (void)args;                                                                \
    (void)n;                                                                   \
    return type_error("Date.prototype." #name " requires Intl");               \
  }
#endif
DATE_LOCALE_FORMATTER(toLocaleString, 0)
DATE_LOCALE_FORMATTER(toLocaleDateString, 1)
DATE_LOCALE_FORMATTER(toLocaleTimeString, 2)
#undef DATE_LOCALE_FORMATTER

static tsv date_call(tsv self, tsv receiver, const tsv *args, uint64_t n,
                     NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)n;
  return from_str(date_format(date_now_value(), DATE_LOCAL));
}

static tsv date_toJSON(tsv self, tsv receiver, const tsv *args, uint64_t n,
                       NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)n;
  tsv object = to_object(receiver);
  if (object == TSV_EXCEPTION)
    return object;
  tsv primitive = number_primitive(object);
  if (primitive == TSV_EXCEPTION)
    return primitive;
  if (is_num(primitive) && !isfinite(to_d(primitive)))
    return TSV_NULL;
  tsv method = get_property(object, date_iso_key());
  if (method == TSV_EXCEPTION)
    return method;
  if (!is_function(method)) {
    type_error("toISOString is not a function");
    return TSV_EXCEPTION;
  }
  return enter_callable(method, object, NULL, 0, TSV_UNDEFINED);
}

STATIC_STR(date_hint_default, "default")
STATIC_STR(date_hint_string, "string")
STATIC_STR(date_hint_number, "number")

static tsv date_toPrimitive(tsv self, tsv receiver, const tsv *args, uint64_t n,
                            NATIVE_NEW_TARGET) {
  (void)self;
  if (!is_object(receiver))
    return date_receiver_error(receiver, " [ @@toPrimitive ]");
  tsv hint = tsllvm_rt_arg(args, n, 0);
  if (is_str(hint)) {
    tsstr *str = as_str(hint);
    if (str_eq(str, date_hint_default()) || str_eq(str, date_hint_string()))
      return ordinary_to_primitive(receiver, true);
    if (str_eq(str, date_hint_number()))
      return ordinary_to_primitive(receiver, false);
  }
  type_error("Invalid hint: Date.prototype [Symbol.toPrimitive]");
  return TSV_EXCEPTION;
}

// Legacy grammar shared by Date.parse and the one-argument constructor.
// Recognize numeric calendar fields, English month/weekday names, a clock,
// the named US offsets accepted by Node, and the GMT offset in toString().
static unsigned date_read_numeral(const uint16_t **p, const uint16_t *end,
                                  int *value) {
  *value = 0;
  const uint16_t *start = *p;
  int digit;
  while (date_read_digits(p, end, 1, &digit)) {
    if (*value < 100000000)
      *value = *value * 10 + digit;
  }
  return *p - start;
}

static bool date_keyword(const uint16_t *word, size_t size, const char *ascii) {
  if (size != strlen(ascii))
    return false;
  for (size_t i = 0; i < size; i++)
    if ((word[i] | 32) != ((unsigned char)ascii[i] | 32))
      return false;
  return true;
}

static double date_parse_legacy(const uint16_t *p, const uint16_t *end) {
  int parts[3] = {1, 1, 1};
  // The legacy parser resumes after the signed ISO zero year token.
  const uint16_t *after_year = p;
  int signed_year;
  if (date_take(&after_year, end, '-') &&
      date_read_digits(&after_year, end, 6, &signed_year) && !signed_year &&
      (after_year == end || *after_year < '0' || *after_year > '9'))
    p = after_year;
  unsigned count = 0;
  int month = 0, offset = 0, meridiem = -1;
  bool has_offset = false, has_clock = false;
  double fields[DATE_FIELDS] = {0};
  while (p < end) {
    if (date_take(&p, end, '(')) {
      unsigned depth = 1;
      while (p < end && depth) {
        depth += *p == '(';
        depth -= *p == ')';
        p++;
      }
      continue;
    }
    if (*p == '+' || *p == '-') {
      int sign = *p++ == '-' ? -1 : 1;
      if (!has_clock && !(has_offset && offset == 0)) {
        if (count)
          return NAN;
        continue;
      }
      int digits, minutes = 0;
      unsigned width = date_read_numeral(&p, end, &digits);
      if (date_take(&p, end, ':')) {
        date_read_numeral(&p, end, &minutes);
      } else if (width == 3 || width == 4) {
        minutes = digits % 100;
        digits /= 100;
      } else if (width < 1 || width > 2) {
        return NAN;
      }
      if (digits > 596523 || minutes > 59)
        return NAN;
      offset = sign * (digits * 60 + minutes);
      has_offset = true;
      continue;
    }
    int value;
    if (date_read_numeral(&p, end, &value)) {
      if (date_take(&p, end, ':')) {
        if (has_clock || value > 24)
          return NAN;
        fields[DATE_HOUR] = value;
        has_clock = true;
        bool final = date_read_numeral(&p, end, &value) != 0;
        fields[DATE_MINUTE] = value;
        if (date_take(&p, end, ':')) {
          final = date_read_numeral(&p, end, &value) != 0;
          fields[DATE_SECOND] = value;
          if (date_take(&p, end, '.')) {
            int digit, ms = 0;
            size_t width = 0;
            while (date_read_digits(&p, end, 1, &digit)) {
              if (width < 3)
                ms = ms * 10 + digit;
              width++;
            }
            if (!width)
              return NAN;
            for (; width < 3; width++)
              ms *= 10;
            fields[DATE_MILLISECOND] = ms;
            continue;
          }
        }
        if (final && p < end && !is_js_ws(*p) && *p != '+' && *p != '-' &&
            !((*p == 'Z' || *p == 'z') &&
              (p + 1 == end || p[1] < 'A' || is_js_ws(p[1]))))
          return NAN;
      } else {
        if (count == 3)
          return NAN;
        parts[count++] = value;
        date_take(&p, end, '-');
      }
      continue;
    }
    if (*p >= 'A' && !is_js_ws(*p)) {
      const uint16_t *word = p++;
      while (p < end && *p >= 'A' && !is_js_ws(*p))
        p++;
      size_t width = p - word;
      bool recognized = false;
      for (unsigned i = 0; width >= 3 && i < 12; i++) {
        if (date_keyword(word, 3, date_months[i])) {
          month = i + 1;
          recognized = true;
          date_take(&p, end, '-');
          break;
        }
      }
      if (!recognized && has_clock) {
        if (date_keyword(word, width, "AM"))
          meridiem = 0;
        else if (date_keyword(word, width, "PM"))
          meridiem = 12;
        recognized =
            date_keyword(word, width, "AM") || date_keyword(word, width, "PM");
      }
      const char *const names[] = {"Z",   "UT",  "UTC", "GMT", "EDT", "EST",
                                   "CDT", "CST", "MDT", "MST", "PDT", "PST"};
      const int hours[] = {0, 0, 0, 0, -4, -5, -5, -6, -6, -7, -7, -8};
      for (unsigned i = 0;
           !recognized && count && i < sizeof hours / sizeof *hours; i++) {
        if (date_keyword(word, width, names[i])) {
          offset = hours[i] * 60;
          has_offset = recognized = true;
        }
      }
      if (!recognized &&
          (count || has_clock || (p < end && *p >= '0' && *p <= '9')))
        return NAN;
      continue;
    }
    if (*p == ')' && count)
      return NAN;
    p++;
  }

  if (!count || (month && count > 2))
    return NAN;
  int year, day;
  if (month) {
    bool year_first = parts[0] < 1 || parts[0] > 31;
    year = year_first ? parts[0] : parts[1];
    day = parts[year_first ? 1 : 0];
  } else if (parts[0] > 31 || parts[0] == 0) {
    year = parts[0];
    month = parts[1];
    day = parts[2];
  } else {
    month = parts[0];
    day = parts[1];
    year = parts[2];
  }
  if (year >= 0 && year < 100)
    year += year < 50 ? 2000 : 1900;
  if (month < 1 || month > 12 || day < 1 || day > 31 ||
      fields[DATE_MINUTE] > 59 || fields[DATE_SECOND] > 59)
    return NAN;
  if (meridiem >= 0) {
    if (fields[DATE_HOUR] > 12)
      return NAN;
    fields[DATE_HOUR] = (int)fields[DATE_HOUR] % 12 + meridiem;
  }
  if (fields[DATE_HOUR] == 24 &&
      (fields[DATE_MINUTE] || fields[DATE_SECOND] || fields[DATE_MILLISECOND]))
    return NAN;
  fields[DATE_YEAR] = year;
  fields[DATE_MONTH] = month - 1;
  fields[DATE_DAY] = day;
  double time = date_make(fields);
  return date_clip(has_offset ? time - offset * 60000.0 : date_to_utc(time));
}

static double date_parse_text(const tsstr *text) {
  const uint16_t *start = text->units, *end = start;
  while (end < start + text->len && *end)
    end++;
  bool iso;
  double time = date_parse_iso(start, end, &iso);
  return iso ? time : date_parse_legacy(start, end);
}
