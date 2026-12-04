#include "AnyCalendarKind.h"
#include "Calendar.h"
#include "ParsedDate.h"
#include "PlainDate.h"

typedef struct {
  int32_t year;
  uint8_t month;
  uint8_t day;
} temporal_iso_date;

typedef struct {
  tsobject object;
  temporal_iso_date date;
} tstemporal_plain_date;

STATIC_STR(temporal_plain_date_brand, "#Temporal.PlainDate")

static void init_temporal_plain_date(void);

static const tstemporal_plain_date *temporal_plain_date(tsv value) {
  if (!is_object(value) ||
      !find_private(as_object(value)->private_elements, TSV_UNDEFINED,
                    temporal_plain_date_brand()))
    return NULL;
  return (const tstemporal_plain_date *)as_object(value);
}

static const tstemporal_plain_date *require_temporal_plain_date(tsv receiver) {
  const tstemporal_plain_date *date = temporal_plain_date(receiver);
  if (!date)
    type_error("Temporal.PlainDate method called on incompatible receiver");
  return date;
}

static PlainDate *temporal_date_native(temporal_iso_date date) {
  temporal_rs_PlainDate_try_new_result result = temporal_rs_PlainDate_try_new(
      date.year, date.month, date.day, AnyCalendarKind_Iso);
  if (result.is_ok)
    return result.ok;
  range_error("Invalid ISO date");
  return NULL;
}

static tsv temporal_date_new(tsv prototype, temporal_iso_date fields) {
  tstemporal_plain_date *date = heap_alloc_layout(sizeof *date, HEAP_OBJECT);
  *date = (tstemporal_plain_date){
      .object = {.header = {0, 0, TSV_HEAP_OBJECT},
                 .properties = {.prototype = prototype}},
      .date = fields,
  };
  add_private(&date->object.private_elements, TSV_UNDEFINED,
              temporal_plain_date_brand(), PRIVATE_FIELD, TSV_TRUE);
  tsv value = (uintptr_t)date;
#if !TSV_USE_JSC
  value |= TSV_NANBOX_OBJECT;
#endif
  return value;
}

static tsv temporal_date_take(PlainDate *date) {
  if (!date)
    return TSV_EXCEPTION;
  temporal_iso_date fields = {
      .year = temporal_rs_PlainDate_year(date),
      .month = temporal_rs_PlainDate_month(date),
      .day = temporal_rs_PlainDate_day(date),
  };
  temporal_rs_PlainDate_destroy(date);
  return temporal_date_new(REALM_STATE(temporal_plain_date_prototype), fields);
}

// With allow_date_string this is ToTemporalCalendarIdentifier: a Temporal
// object with a calendar supplies its own. PlainDate is the only such type
// linked so far, and its calendar is always ISO. Without it, only a calendar
// identifier string is accepted, as the PlainDate constructor requires.
static bool temporal_iso_calendar(tsv input, bool allow_date_string) {
  if (allow_date_string && temporal_plain_date(input))
    return true;
  if (!is_str(input)) {
    type_error("Expected a calendar identifier");
    return false;
  }
  size_t length;
  uint8_t *bytes =
      node_buffer_encode_alloc(as_str(input), NODE_ENCODING_UTF8, &length);
  DiplomatStringView text = {(const char *)bytes, length};
  bool iso;
  if (allow_date_string) {
    temporal_rs_AnyCalendarKind_parse_temporal_calendar_string_result result =
        temporal_rs_AnyCalendarKind_parse_temporal_calendar_string(text);
    iso = result.is_ok && result.ok == AnyCalendarKind_Iso;
  } else {
    temporal_rs_AnyCalendarKind_get_for_str_result result =
        temporal_rs_AnyCalendarKind_get_for_str(text);
    iso = result.is_ok && result.ok == AnyCalendarKind_Iso;
  }
  free(bytes);
  if (!iso)
    range_error("Invalid or unsupported calendar identifier");
  return iso;
}

typedef struct {
  double day;
  double month;
  double year;
  char month_code[4];
  size_t month_code_length;
} temporal_date_fields;

static bool temporal_date_integer_field(tsv input, const char *key,
                                        bool positive, double *number) {
  tsv value = get_property(input, ascii(key));
  if (value == TSV_EXCEPTION)
    return false;
  if (value == TSV_UNDEFINED) {
    *number = NAN;
    return true;
  }
  if (!temporal_integer(value, number))
    return false;
  if (positive && *number <= 0) {
    range_error("Calendar day and month fields must be positive");
    return false;
  }
  return true;
}

static bool temporal_date_read_month_code(tsv value,
                                          temporal_date_fields *fields) {
  if (is_object(value))
    value = object_to_primitive(value, true, false);
  if (value == TSV_EXCEPTION)
    return false;
  if (!is_str(value)) {
    type_error("Expected a month code string");
    return false;
  }
  tsstr *code = as_str(value);
  const uint16_t *units = code->units;
  size_t length = code->len;
  if ((length != 3 && length != 4) || units[0] != 'M' || units[1] < '0' ||
      units[1] > '9' || units[2] < '0' || units[2] > '9' ||
      (length == 4 ? units[3] != 'L' : units[1] == '0' && units[2] == '0')) {
    range_error("Invalid month code");
    return false;
  }
  for (size_t i = 0; i < length; i++)
    fields->month_code[i] = (char)units[i];
  fields->month_code_length = length;
  return true;
}

static bool temporal_date_read_fields(tsv input, temporal_date_fields *fields) {
  if (!temporal_date_integer_field(input, "day", true, &fields->day) ||
      !temporal_date_integer_field(input, "month", true, &fields->month))
    return false;
  tsv month_code = get_property(input, ascii("monthCode"));
  if (month_code != TSV_UNDEFINED &&
      !temporal_date_read_month_code(month_code, fields))
    return false;
  return temporal_date_integer_field(input, "year", false, &fields->year);
}

static bool temporal_date_partial(const temporal_date_fields *fields,
                                  PartialDate *partial) {
  // The provider checks ISO ranges and resolves month codes after reading
  // overflow. Saturation to the ABI's maximum preserves those checks.
  if (!isnan(fields->year)) {
    if (fields->year < INT32_MIN || fields->year > INT32_MAX) {
      range_error("Invalid ISO year");
      return false;
    }
    partial->year = (OptionI32){.ok = (int32_t)fields->year, .is_ok = true};
  }
  if (!isnan(fields->month))
    partial->month = (OptionU8){.ok = (uint8_t)fmin(fields->month, UINT8_MAX),
                                .is_ok = true};
  if (!isnan(fields->day))
    partial->day =
        (OptionU8){.ok = (uint8_t)fmin(fields->day, UINT8_MAX), .is_ok = true};
  partial->month_code =
      (DiplomatStringView){fields->month_code, fields->month_code_length};
  return true;
}

static PlainDate *temporal_date_error(TemporalError error) {
  if (error.kind == ErrorKind_Type)
    type_error("Invalid date property bag");
  else
    range_error("Invalid ISO date");
  return NULL;
}

static PlainDate *to_temporal_date(tsv input, tsv options) {
  const char *service = "Temporal.PlainDate.from";
  ArithmeticOverflow overflow;
  const tstemporal_plain_date *existing = temporal_plain_date(input);
  if (existing) {
    temporal_iso_date fields = existing->date;
    return temporal_overflow(options, service, &overflow)
               ? temporal_date_native(fields)
               : NULL;
  }
  if (is_object(input)) {
    tsv calendar = get_property(input, ascii("calendar"));
    if (calendar == TSV_EXCEPTION ||
        (calendar != TSV_UNDEFINED && !temporal_iso_calendar(calendar, true)))
      return NULL;
    temporal_date_fields fields = {0};
    PartialDate partial = {.calendar = AnyCalendarKind_Iso};
    if (!temporal_date_read_fields(input, &fields) ||
        !temporal_overflow(options, service, &overflow) ||
        !temporal_date_partial(&fields, &partial))
      return NULL;
    temporal_rs_PlainDate_from_partial_result result =
        temporal_rs_PlainDate_from_partial(
            partial,
            (ArithmeticOverflow_option){.ok = overflow, .is_ok = true});
    return result.is_ok ? result.ok : temporal_date_error(result.err);
  }
  if (!is_str(input)) {
    type_error("Expected a date property bag or an ISO date string");
    return NULL;
  }
  tsstr *text = as_str(input);
  temporal_rs_ParsedDate_from_utf16_result parsed =
      temporal_rs_ParsedDate_from_utf16(
          (DiplomatString16View){text->units, text->len});
  if (!parsed.is_ok)
    return temporal_date_error(parsed.err);
  PlainDate *date = NULL;
  if (temporal_overflow(options, service, &overflow)) {
    temporal_rs_PlainDate_from_parsed_result result =
        temporal_rs_PlainDate_from_parsed(parsed.ok);
    if (!result.is_ok)
      temporal_date_error(result.err);
    else if (!temporal_rs_Calendar_is_iso(
                 temporal_rs_PlainDate_calendar(result.ok))) {
      temporal_rs_PlainDate_destroy(result.ok);
      range_error("Only the ISO calendar is supported");
    } else
      date = result.ok;
  }
  temporal_rs_ParsedDate_destroy(parsed.ok);
  return date;
}

#define DATE_NATIVE(name)                                                      \
  static tsv temporal_date_##name(                                             \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t count __attribute__((unused)), NATIVE_NEW_TARGET)

DATE_NATIVE(call) {
  return type_error(
      "Class constructor PlainDate cannot be invoked without 'new'");
}

DATE_NATIVE(construct) {
  double year, month, day;
  if (!temporal_integer(tsllvm_rt_arg(args, count, 0), &year) ||
      !temporal_integer(tsllvm_rt_arg(args, count, 1), &month) ||
      !temporal_integer(tsllvm_rt_arg(args, count, 2), &day))
    return TSV_EXCEPTION;
  tsv calendar = tsllvm_rt_arg(args, count, 3);
  if (calendar != TSV_UNDEFINED && !temporal_iso_calendar(calendar, false))
    return TSV_EXCEPTION;
  if (year < INT32_MIN || year > INT32_MAX || month < 1 || month > 12 ||
      day < 1 || day > 31)
    return range_error("Invalid ISO date");
  temporal_iso_date fields = {
      .year = (int32_t)year, .month = (uint8_t)month, .day = (uint8_t)day};
  PlainDate *date = temporal_date_native(fields);
  if (!date)
    return TSV_EXCEPTION;
  temporal_rs_PlainDate_destroy(date);
  tsv prototype = LAZY_CONSTRUCTOR_PROTOTYPE(
      new_target, temporal_plain_date_prototype, init_temporal_plain_date);
  return prototype == TSV_EXCEPTION ? prototype
                                    : temporal_date_new(prototype, fields);
}

DATE_NATIVE(from) {
  return temporal_date_take(to_temporal_date(tsllvm_rt_arg(args, count, 0),
                                             tsllvm_rt_arg(args, count, 1)));
}

DATE_NATIVE(with) {
  const tstemporal_plain_date *date = require_temporal_plain_date(receiver);
  if (!date)
    return TSV_EXCEPTION;
  temporal_iso_date original = date->date;
  tsv input = tsllvm_rt_arg(args, count, 0);
  temporal_date_fields fields = {0};
  if (!require_partial_temporal_object(input) ||
      !temporal_date_read_fields(input, &fields))
    return TSV_EXCEPTION;
  if (isnan(fields.day) && isnan(fields.month) && isnan(fields.year) &&
      fields.month_code_length == 0)
    return type_error("Expected at least one date field");
  ArithmeticOverflow overflow;
  PartialDate partial = {.calendar = AnyCalendarKind_Iso};
  if (!temporal_overflow(tsllvm_rt_arg(args, count, 1),
                         "Temporal.PlainDate.prototype.with", &overflow) ||
      !temporal_date_partial(&fields, &partial))
    return TSV_EXCEPTION;
  PlainDate *native_date = temporal_date_native(original);
  if (!native_date)
    return TSV_EXCEPTION;
  temporal_rs_PlainDate_with_result result = temporal_rs_PlainDate_with(
      native_date, partial,
      (ArithmeticOverflow_option){.ok = overflow, .is_ok = true});
  temporal_rs_PlainDate_destroy(native_date);
  return temporal_date_take(result.is_ok ? result.ok
                                         : temporal_date_error(result.err));
}

DATE_NATIVE(with_calendar) {
  const tstemporal_plain_date *date = require_temporal_plain_date(receiver);
  if (!date)
    return TSV_EXCEPTION;
  temporal_iso_date fields = date->date;
  tsv input = tsllvm_rt_arg(args, count, 0);
  if (!temporal_iso_calendar(input, true))
    return TSV_EXCEPTION;
  return temporal_date_new(REALM_STATE(temporal_plain_date_prototype), fields);
}

DATE_NATIVE(compare) {
  PlainDate *left =
      to_temporal_date(tsllvm_rt_arg(args, count, 0), TSV_UNDEFINED);
  if (!left)
    return TSV_EXCEPTION;
  PlainDate *right =
      to_temporal_date(tsllvm_rt_arg(args, count, 1), TSV_UNDEFINED);
  tsv result = TSV_EXCEPTION;
  if (right) {
    result = from_d(temporal_rs_PlainDate_compare(left, right));
    temporal_rs_PlainDate_destroy(right);
  }
  temporal_rs_PlainDate_destroy(left);
  return result;
}

DATE_NATIVE(equals) {
  const tstemporal_plain_date *date = require_temporal_plain_date(receiver);
  if (!date)
    return TSV_EXCEPTION;
  temporal_iso_date fields = date->date;
  PlainDate *other =
      to_temporal_date(tsllvm_rt_arg(args, count, 0), TSV_UNDEFINED);
  if (!other)
    return TSV_EXCEPTION;
  bool equal = fields.year == temporal_rs_PlainDate_year(other) &&
               fields.month == temporal_rs_PlainDate_month(other) &&
               fields.day == temporal_rs_PlainDate_day(other);
  temporal_rs_PlainDate_destroy(other);
  return from_bool(equal);
}

#define DATE_FIELD(name)                                                       \
  DATE_NATIVE(get_##name) {                                                    \
    const tstemporal_plain_date *date = require_temporal_plain_date(receiver); \
    return date ? from_d(date->date.name) : TSV_EXCEPTION;                     \
  }
DATE_FIELD(year)
DATE_FIELD(month)
DATE_FIELD(day)
#undef DATE_FIELD

DATE_NATIVE(get_calendar_id) {
  return require_temporal_plain_date(receiver) ? from_str(ascii("iso8601"))
                                               : TSV_EXCEPTION;
}

DATE_NATIVE(get_era) {
  return require_temporal_plain_date(receiver) ? TSV_UNDEFINED : TSV_EXCEPTION;
}

DATE_NATIVE(get_month_code) {
  const tstemporal_plain_date *date = require_temporal_plain_date(receiver);
  if (!date)
    return TSV_EXCEPTION;
  uint8_t month = date->date.month;
  char code[] = {'M', (char)('0' + month / 10), (char)('0' + month % 10)};
  return from_str(str_from_ascii(code, sizeof code));
}

#define DATE_GETTERS(FIELD)                                                    \
  FIELD(dayOfWeek, day_of_week, uint16_t, from_d)                              \
  FIELD(dayOfYear, day_of_year, uint16_t, from_d)                              \
  FIELD(daysInWeek, days_in_week, uint16_t, from_d)                            \
  FIELD(daysInMonth, days_in_month, uint16_t, from_d)                          \
  FIELD(daysInYear, days_in_year, uint16_t, from_d)                            \
  FIELD(monthsInYear, months_in_year, uint16_t, from_d)                        \
  FIELD(inLeapYear, in_leap_year, bool, from_bool)

#define DATE_GETTER(property, name, type, box)                                 \
  DATE_NATIVE(get_##name) {                                                    \
    const tstemporal_plain_date *date = require_temporal_plain_date(receiver); \
    if (!date)                                                                 \
      return TSV_EXCEPTION;                                                    \
    PlainDate *native_date = temporal_date_native(date->date);                 \
    if (!native_date)                                                          \
      return TSV_EXCEPTION;                                                    \
    type value = temporal_rs_PlainDate_##name(native_date);                    \
    temporal_rs_PlainDate_destroy(native_date);                                \
    return box(value);                                                         \
  }
DATE_GETTERS(DATE_GETTER)
#undef DATE_GETTER

#define DATE_WEEK_GETTER(name)                                                 \
  DATE_NATIVE(get_##name) {                                                    \
    const tstemporal_plain_date *date = require_temporal_plain_date(receiver); \
    if (!date)                                                                 \
      return TSV_EXCEPTION;                                                    \
    PlainDate *native_date = temporal_date_native(date->date);                 \
    if (!native_date)                                                          \
      return TSV_EXCEPTION;                                                    \
    temporal_rs_PlainDate_##name##_result result =                             \
        temporal_rs_PlainDate_##name(native_date);                             \
    temporal_rs_PlainDate_destroy(native_date);                                \
    return result.is_ok ? from_d(result.ok) : TSV_UNDEFINED;                   \
  }
DATE_WEEK_GETTER(week_of_year)
DATE_WEEK_GETTER(year_of_week)
#undef DATE_WEEK_GETTER

static tsv temporal_date_arithmetic(tsv receiver, tsv input, tsv options,
                                    bool subtract) {
  const tstemporal_plain_date *date = require_temporal_plain_date(receiver);
  if (!date)
    return TSV_EXCEPTION;
  PlainDate *left = temporal_date_native(date->date);
  if (!left)
    return TSV_EXCEPTION;
  Duration *duration = to_temporal_duration(input);
  ArithmeticOverflow overflow;
  PlainDate *result = NULL;
  if (duration) {
    if (temporal_overflow(options, "Temporal.PlainDate", &overflow)) {
      ArithmeticOverflow_option mode = {.ok = overflow, .is_ok = true};
      if (subtract) {
        temporal_rs_PlainDate_subtract_result difference =
            temporal_rs_PlainDate_subtract(left, duration, mode);
        result = difference.is_ok ? difference.ok
                                  : temporal_date_error(difference.err);
      } else {
        temporal_rs_PlainDate_add_result sum =
            temporal_rs_PlainDate_add(left, duration, mode);
        result = sum.is_ok ? sum.ok : temporal_date_error(sum.err);
      }
    }
    temporal_rs_Duration_destroy(duration);
  }
  temporal_rs_PlainDate_destroy(left);
  return temporal_date_take(result);
}

DATE_NATIVE(add) {
  return temporal_date_arithmetic(receiver, tsllvm_rt_arg(args, count, 0),
                                  tsllvm_rt_arg(args, count, 1), false);
}

DATE_NATIVE(subtract) {
  return temporal_date_arithmetic(receiver, tsllvm_rt_arg(args, count, 0),
                                  tsllvm_rt_arg(args, count, 1), true);
}

static tsv temporal_date_difference(tsv receiver, tsv input, tsv options,
                                    bool since) {
  const tstemporal_plain_date *date = require_temporal_plain_date(receiver);
  if (!date)
    return TSV_EXCEPTION;
  PlainDate *left = temporal_date_native(date->date);
  if (!left)
    return TSV_EXCEPTION;
  PlainDate *right = to_temporal_date(input, TSV_UNDEFINED);
  DifferenceSettings settings = {0};
  Duration *result = NULL;
  if (right) {
    if (temporal_difference_options(options, "Temporal.PlainDate", &settings)) {
      if (since) {
        temporal_rs_PlainDate_since_result difference =
            temporal_rs_PlainDate_since(left, right, settings);
        if (difference.is_ok)
          result = difference.ok;
        else
          temporal_date_error(difference.err);
      } else {
        temporal_rs_PlainDate_until_result difference =
            temporal_rs_PlainDate_until(left, right, settings);
        if (difference.is_ok)
          result = difference.ok;
        else
          temporal_date_error(difference.err);
      }
    }
    temporal_rs_PlainDate_destroy(right);
  }
  temporal_rs_PlainDate_destroy(left);
  return result ? temporal_duration_take(result) : TSV_EXCEPTION;
}

DATE_NATIVE(until) {
  return temporal_date_difference(receiver, tsllvm_rt_arg(args, count, 0),
                                  tsllvm_rt_arg(args, count, 1), false);
}

DATE_NATIVE(since) {
  return temporal_date_difference(receiver, tsllvm_rt_arg(args, count, 0),
                                  tsllvm_rt_arg(args, count, 1), true);
}

static tsv temporal_date_string(tsv receiver, tsv options) {
  const tstemporal_plain_date *date = require_temporal_plain_date(receiver);
  if (!date)
    return TSV_EXCEPTION;
  temporal_iso_date fields = date->date;
  if (options != TSV_UNDEFINED && !is_object(options))
    return type_error("Temporal options must be an object");
  static const char *const cal_names[] = {"auto", "always", "never",
                                          "critical"};
  int display =
      intl_string_option(options, "Temporal.PlainDate.prototype.toString",
                         "calendarName", cal_names, 4, DisplayCalendar_Auto);
  if (display < 0)
    return TSV_EXCEPTION;
  PlainDate *native_date = temporal_date_native(fields);
  if (!native_date)
    return TSV_EXCEPTION;
  DiplomatWrite *write = diplomat_buffer_write_create(32);
  temporal_rs_PlainDate_to_ixdtf_string(native_date, (DisplayCalendar)display,
                                        write);
  temporal_rs_PlainDate_destroy(native_date);
  tsv value = from_str(str_from_ascii(diplomat_buffer_write_get_bytes(write),
                                      diplomat_buffer_write_len(write)));
  diplomat_buffer_write_destroy(write);
  return value;
}

DATE_NATIVE(to_string) {
  return temporal_date_string(receiver, tsllvm_rt_arg(args, count, 0));
}

DATE_NATIVE(to_json) { return temporal_date_string(receiver, TSV_UNDEFINED); }

DATE_NATIVE(value_of) {
  return type_error("Cannot convert Temporal.PlainDate to a primitive");
}

static void init_temporal_plain_date(void) {
  if (REALM_STATE(temporal_plain_date_constructor))
    return;
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  tsv constructor = builtin_constructor(
      temporal_date_call, temporal_date_construct, "PlainDate", 3, prototype);
  REALM_STATE(temporal_plain_date_constructor) = constructor;
  REALM_STATE(temporal_plain_date_prototype) = prototype;
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("Temporal.PlainDate")), CONFIGURABLE);
#define DATE_METHOD(owner, name, callback, length)                             \
  define(as_object(owner), ascii(name),                                        \
         native(temporal_date_##callback, name, length),                       \
         WRITABLE | CONFIGURABLE);
  DATE_METHOD(constructor, "from", from, 1)
  DATE_METHOD(constructor, "compare", compare, 2)
  DATE_METHOD(prototype, "with", with, 1)
  DATE_METHOD(prototype, "withCalendar", with_calendar, 1)
  DATE_METHOD(prototype, "add", add, 1)
  DATE_METHOD(prototype, "subtract", subtract, 1)
  DATE_METHOD(prototype, "until", until, 1)
  DATE_METHOD(prototype, "since", since, 1)
  DATE_METHOD(prototype, "equals", equals, 1)
  DATE_METHOD(prototype, "toString", to_string, 0)
  DATE_METHOD(prototype, "toJSON", to_json, 0)
  DATE_METHOD(prototype, "valueOf", value_of, 0)
#undef DATE_METHOD
#define DATE_ACCESSOR(name, callback)                                          \
  builtin_getter(prototype, ascii(#name), temporal_date_get_##callback,        \
                 "get " #name);
  DATE_ACCESSOR(calendarId, calendar_id)
  DATE_ACCESSOR(era, era)
  DATE_ACCESSOR(eraYear, era)
  DATE_ACCESSOR(year, year)
  DATE_ACCESSOR(month, month)
  DATE_ACCESSOR(monthCode, month_code)
  DATE_ACCESSOR(day, day)
  DATE_ACCESSOR(weekOfYear, week_of_year)
  DATE_ACCESSOR(yearOfWeek, year_of_week)
#define DATE_GETTER(property, name, type, box) DATE_ACCESSOR(property, name)
  DATE_GETTERS(DATE_GETTER)
#undef DATE_GETTER
#undef DATE_ACCESSOR
}

#undef DATE_NATIVE
#undef DATE_GETTERS
