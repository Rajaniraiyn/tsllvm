#include "PlainTime.h"

#define TIME_FIELDS(FIELD)                                                     \
  FIELD(hour, 23)                                                              \
  FIELD(minute, 59)                                                            \
  FIELD(second, 59)                                                            \
  FIELD(millisecond, 999)                                                      \
  FIELD(microsecond, 999)                                                      \
  FIELD(nanosecond, 999)

typedef enum {
#define TIME_FIELD(name, max) TIME_##name,
  TIME_FIELDS(TIME_FIELD)
#undef TIME_FIELD
      TIME_FIELD_COUNT
} temporal_time_field;

typedef struct {
  tsobject object;
  uint16_t fields[TIME_FIELD_COUNT];
} tstemporal_plain_time;

STATIC_STR(temporal_plain_time_brand, "#Temporal.PlainTime")

static void init_temporal_plain_time(void);

static const tstemporal_plain_time *temporal_plain_time(tsv value) {
  if (!is_object(value) ||
      !find_private(as_object(value)->private_elements, TSV_UNDEFINED,
                    temporal_plain_time_brand()))
    return NULL;
  return (const tstemporal_plain_time *)as_object(value);
}

static const tstemporal_plain_time *require_temporal_plain_time(tsv receiver) {
  const tstemporal_plain_time *time = temporal_plain_time(receiver);
  if (!time)
    type_error("Temporal.PlainTime method called on incompatible receiver");
  return time;
}

static PlainTime *temporal_time_create_native(const uint16_t *fields) {
  temporal_rs_PlainTime_try_new_result result = temporal_rs_PlainTime_try_new(
      (uint8_t)fields[TIME_hour], (uint8_t)fields[TIME_minute],
      (uint8_t)fields[TIME_second], fields[TIME_millisecond],
      fields[TIME_microsecond], fields[TIME_nanosecond]);
  if (result.is_ok)
    return result.ok;
  range_error("Invalid time");
  return NULL;
}

static PlainTime *temporal_time_regulate(const double *fields,
                                         ArithmeticOverflow overflow) {
  static const uint16_t maximums[] = {
#define TIME_FIELD(name, max) max,
      TIME_FIELDS(TIME_FIELD)
#undef TIME_FIELD
  };
  uint16_t values[TIME_FIELD_COUNT];
  for (size_t i = 0; i < TIME_FIELD_COUNT; i++) {
    double value = fields[i];
    if (overflow == ArithmeticOverflow_Constrain)
      value = fmax(0, fmin(value, maximums[i]));
    else if (value < 0 || value > maximums[i]) {
      range_error("Invalid time");
      return NULL;
    }
    values[i] = (uint16_t)value;
  }
  return temporal_time_create_native(values);
}

static tsv temporal_time_take(PlainTime *native_time, tsv prototype) {
  tstemporal_plain_time *time = heap_alloc_layout(sizeof *time, HEAP_OBJECT);
  *time = (tstemporal_plain_time){
      .object = {.header = {0, 0, TSV_HEAP_OBJECT},
                 .properties = {.prototype = prototype}},
      .fields =
          {
#define TIME_FIELD(name, max) temporal_rs_PlainTime_##name(native_time),
              TIME_FIELDS(TIME_FIELD)
#undef TIME_FIELD
          },
  };
  temporal_rs_PlainTime_destroy(native_time);
  add_private(&time->object.private_elements, TSV_UNDEFINED,
              temporal_plain_time_brand(), PRIVATE_FIELD, TSV_TRUE);
  tsv value = (uintptr_t)time;
#if !TSV_USE_JSC
  value |= TSV_NANBOX_OBJECT;
#endif
  return value;
}

static tsv temporal_time_result(PlainTime *time) {
  return time ? temporal_time_take(time,
                                   REALM_STATE(temporal_plain_time_prototype))
              : TSV_EXCEPTION;
}

static bool temporal_time_read_fields(tsv input, double *fields) {
  // Property getters and conversions run in lexicographic order.
  static const struct {
    const char *name;
    temporal_time_field field;
  } properties[] = {
      {"hour", TIME_hour},
      {"microsecond", TIME_microsecond},
      {"millisecond", TIME_millisecond},
      {"minute", TIME_minute},
      {"nanosecond", TIME_nanosecond},
      {"second", TIME_second},
  };
  bool present = false;
  for (size_t i = 0; i < TIME_FIELD_COUNT; i++) {
    tsv value = get_property(input, ascii(properties[i].name));
    if (value == TSV_EXCEPTION)
      return false;
    if (value == TSV_UNDEFINED)
      continue;
    if (!temporal_integer(value, &fields[properties[i].field]))
      return false;
    present = true;
  }
  if (!present)
    type_error("Expected at least one time field");
  return present;
}

static PlainTime *to_temporal_time(tsv input, tsv options) {
  const char *service = "Temporal.PlainTime.from";
  ArithmeticOverflow overflow;
  const tstemporal_plain_time *existing = temporal_plain_time(input);
  if (existing) {
    uint16_t fields[TIME_FIELD_COUNT];
    memcpy(fields, existing->fields, sizeof fields);
    return temporal_overflow(options, service, &overflow)
               ? temporal_time_create_native(fields)
               : NULL;
  }
  if (is_object(input)) {
    double fields[TIME_FIELD_COUNT] = {0};
    return temporal_time_read_fields(input, fields) &&
                   temporal_overflow(options, service, &overflow)
               ? temporal_time_regulate(fields, overflow)
               : NULL;
  }
  if (!is_str(input)) {
    type_error("Expected a time property bag or an ISO time string");
    return NULL;
  }
  tsstr *text = as_str(input);
  temporal_rs_PlainTime_from_utf16_result parsed =
      temporal_rs_PlainTime_from_utf16(
          (DiplomatString16View){text->units, text->len});
  if (!parsed.is_ok) {
    range_error("Invalid time string");
    return NULL;
  }
  if (temporal_overflow(options, service, &overflow))
    return parsed.ok;
  temporal_rs_PlainTime_destroy(parsed.ok);
  return NULL;
}

#define TIME_NATIVE(name)                                                      \
  static tsv temporal_time_##name(                                             \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t count __attribute__((unused)), NATIVE_NEW_TARGET)

TIME_NATIVE(call) {
  return type_error(
      "Class constructor PlainTime cannot be invoked without 'new'");
}

TIME_NATIVE(construct) {
  double fields[TIME_FIELD_COUNT] = {0};
  for (size_t i = 0; i < TIME_FIELD_COUNT && i < count; i++)
    if (!temporal_integer(args[i], &fields[i]))
      return TSV_EXCEPTION;
  PlainTime *time = temporal_time_regulate(fields, ArithmeticOverflow_Reject);
  if (!time)
    return TSV_EXCEPTION;
  tsv prototype = LAZY_CONSTRUCTOR_PROTOTYPE(
      new_target, temporal_plain_time_prototype, init_temporal_plain_time);
  if (prototype == TSV_EXCEPTION) {
    temporal_rs_PlainTime_destroy(time);
    return prototype;
  }
  return temporal_time_take(time, prototype);
}

TIME_NATIVE(from) {
  return temporal_time_result(to_temporal_time(tsllvm_rt_arg(args, count, 0),
                                               tsllvm_rt_arg(args, count, 1)));
}

#define TIME_FIELD(name, max)                                                  \
  TIME_NATIVE(get_##name) {                                                    \
    const tstemporal_plain_time *time = require_temporal_plain_time(receiver); \
    return time ? from_d(time->fields[TIME_##name]) : TSV_EXCEPTION;           \
  }
TIME_FIELDS(TIME_FIELD)
#undef TIME_FIELD

TIME_NATIVE(with) {
  const tstemporal_plain_time *time = require_temporal_plain_time(receiver);
  if (!time)
    return TSV_EXCEPTION;
  tsv input = tsllvm_rt_arg(args, count, 0);
  if (!is_object(input) || temporal_plain_time(input))
    return type_error("Expected a partial time property bag");
  tsv calendar = get_property(input, ascii("calendar"));
  if (calendar == TSV_EXCEPTION)
    return calendar;
  if (calendar != TSV_UNDEFINED)
    return type_error("Expected a partial time property bag");
  tsv zone = get_property(input, ascii("timeZone"));
  if (zone == TSV_EXCEPTION)
    return zone;
  if (zone != TSV_UNDEFINED)
    return type_error("Expected a partial time property bag");
  double fields[TIME_FIELD_COUNT];
  for (size_t i = 0; i < TIME_FIELD_COUNT; i++)
    fields[i] = time->fields[i];
  ArithmeticOverflow overflow;
  if (!temporal_time_read_fields(input, fields) ||
      !temporal_overflow(tsllvm_rt_arg(args, count, 1),
                         "Temporal.PlainTime.prototype.with", &overflow))
    return TSV_EXCEPTION;
  return temporal_time_result(temporal_time_regulate(fields, overflow));
}

TIME_NATIVE(compare) {
  PlainTime *left =
      to_temporal_time(tsllvm_rt_arg(args, count, 0), TSV_UNDEFINED);
  if (!left)
    return TSV_EXCEPTION;
  PlainTime *right =
      to_temporal_time(tsllvm_rt_arg(args, count, 1), TSV_UNDEFINED);
  tsv result = TSV_EXCEPTION;
  if (right) {
    result = from_d(temporal_rs_PlainTime_compare(left, right));
    temporal_rs_PlainTime_destroy(right);
  }
  temporal_rs_PlainTime_destroy(left);
  return result;
}

TIME_NATIVE(equals) {
  const tstemporal_plain_time *time = require_temporal_plain_time(receiver);
  if (!time)
    return TSV_EXCEPTION;
  PlainTime *left = temporal_time_create_native(time->fields);
  if (!left)
    return TSV_EXCEPTION;
  PlainTime *right =
      to_temporal_time(tsllvm_rt_arg(args, count, 0), TSV_UNDEFINED);
  tsv result = TSV_EXCEPTION;
  if (right) {
    result = from_bool(temporal_rs_PlainTime_equals(left, right));
    temporal_rs_PlainTime_destroy(right);
  }
  temporal_rs_PlainTime_destroy(left);
  return result;
}

static tsv temporal_time_arithmetic(tsv receiver, tsv input, bool subtract) {
  const tstemporal_plain_time *time = require_temporal_plain_time(receiver);
  if (!time)
    return TSV_EXCEPTION;
  PlainTime *left = temporal_time_create_native(time->fields);
  if (!left)
    return TSV_EXCEPTION;
  Duration *duration = to_temporal_duration(input);
  if (!duration) {
    temporal_rs_PlainTime_destroy(left);
    return TSV_EXCEPTION;
  }
  PlainTime *result = NULL;
  if (subtract) {
    temporal_rs_PlainTime_subtract_result difference =
        temporal_rs_PlainTime_subtract(left, duration);
    if (difference.is_ok)
      result = difference.ok;
  } else {
    temporal_rs_PlainTime_add_result sum =
        temporal_rs_PlainTime_add(left, duration);
    if (sum.is_ok)
      result = sum.ok;
  }
  temporal_rs_Duration_destroy(duration);
  temporal_rs_PlainTime_destroy(left);
  return result ? temporal_time_result(result)
                : range_error("Invalid time arithmetic");
}

TIME_NATIVE(add) {
  return temporal_time_arithmetic(receiver, tsllvm_rt_arg(args, count, 0),
                                  false);
}

TIME_NATIVE(subtract) {
  return temporal_time_arithmetic(receiver, tsllvm_rt_arg(args, count, 0),
                                  true);
}

static tsv temporal_time_difference(tsv receiver, tsv input, tsv options,
                                    bool since) {
  const tstemporal_plain_time *time = require_temporal_plain_time(receiver);
  if (!time)
    return TSV_EXCEPTION;
  PlainTime *left = temporal_time_create_native(time->fields);
  if (!left)
    return TSV_EXCEPTION;
  PlainTime *right = to_temporal_time(input, TSV_UNDEFINED);
  DifferenceSettings settings = {0};
  Duration *result = NULL;
  if (right) {
    if (temporal_difference_options(options, "Temporal.PlainTime", &settings)) {
      if (since) {
        temporal_rs_PlainTime_since_result difference =
            temporal_rs_PlainTime_since(left, right, settings);
        if (difference.is_ok)
          result = difference.ok;
      } else {
        temporal_rs_PlainTime_until_result difference =
            temporal_rs_PlainTime_until(left, right, settings);
        if (difference.is_ok)
          result = difference.ok;
      }
      if (!result)
        range_error("Invalid time difference");
    }
    temporal_rs_PlainTime_destroy(right);
  }
  temporal_rs_PlainTime_destroy(left);
  return result ? temporal_duration_take(result) : TSV_EXCEPTION;
}

TIME_NATIVE(until) {
  return temporal_time_difference(receiver, tsllvm_rt_arg(args, count, 0),
                                  tsllvm_rt_arg(args, count, 1), false);
}

TIME_NATIVE(since) {
  return temporal_time_difference(receiver, tsllvm_rt_arg(args, count, 0),
                                  tsllvm_rt_arg(args, count, 1), true);
}

TIME_NATIVE(round) {
  const tstemporal_plain_time *time = require_temporal_plain_time(receiver);
  if (!time)
    return TSV_EXCEPTION;
  uint16_t fields[TIME_FIELD_COUNT];
  memcpy(fields, time->fields, sizeof fields);
  RoundingOptions options = {0};
  if (!temporal_round_options(tsllvm_rt_arg(args, count, 0),
                              "Temporal.PlainTime.prototype.round", &options))
    return TSV_EXCEPTION;
  PlainTime *native_time = temporal_time_create_native(fields);
  if (!native_time)
    return TSV_EXCEPTION;
  temporal_rs_PlainTime_round_result result =
      temporal_rs_PlainTime_round(native_time, options);
  temporal_rs_PlainTime_destroy(native_time);
  return result.is_ok ? temporal_time_result(result.ok)
                      : range_error("Invalid time rounding options");
}

static tsv temporal_time_string(tsv receiver, tsv options) {
  const tstemporal_plain_time *time = require_temporal_plain_time(receiver);
  if (!time)
    return TSV_EXCEPTION;
  uint16_t fields[TIME_FIELD_COUNT];
  memcpy(fields, time->fields, sizeof fields);
  ToStringRoundingOptions format = {0};
  if (!temporal_string_options(options, "Temporal.PlainTime.prototype.toString",
                               &format))
    return TSV_EXCEPTION;
  if (format.smallest_unit.is_ok && format.smallest_unit.ok > Unit_Minute)
    return range_error("Invalid time string precision");
  PlainTime *native_time = temporal_time_create_native(fields);
  if (!native_time)
    return TSV_EXCEPTION;
  DiplomatWrite *write = diplomat_buffer_write_create(24);
  temporal_rs_PlainTime_to_ixdtf_string_result result =
      temporal_rs_PlainTime_to_ixdtf_string(native_time, format, write);
  temporal_rs_PlainTime_destroy(native_time);
  tsv value =
      result.is_ok
          ? from_str(str_from_ascii(diplomat_buffer_write_get_bytes(write),
                                    diplomat_buffer_write_len(write)))
          : range_error("Invalid time formatting options");
  diplomat_buffer_write_destroy(write);
  return value;
}

TIME_NATIVE(to_string) {
  return temporal_time_string(receiver, tsllvm_rt_arg(args, count, 0));
}

TIME_NATIVE(to_json) { return temporal_time_string(receiver, TSV_UNDEFINED); }

TIME_NATIVE(value_of) {
  return type_error("Cannot convert Temporal.PlainTime to a primitive");
}

static void init_temporal_plain_time(void) {
  if (REALM_STATE(temporal_plain_time_constructor))
    return;
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  tsv constructor = builtin_constructor(
      temporal_time_call, temporal_time_construct, "PlainTime", 0, prototype);
  REALM_STATE(temporal_plain_time_constructor) = constructor;
  REALM_STATE(temporal_plain_time_prototype) = prototype;
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("Temporal.PlainTime")), CONFIGURABLE);
#define TIME_METHOD(owner, name, callback, length)                             \
  define(as_object(owner), ascii(name),                                        \
         native(temporal_time_##callback, name, length),                       \
         WRITABLE | CONFIGURABLE);
  TIME_METHOD(constructor, "from", from, 1)
  TIME_METHOD(constructor, "compare", compare, 2)
  TIME_METHOD(prototype, "add", add, 1)
  TIME_METHOD(prototype, "subtract", subtract, 1)
  TIME_METHOD(prototype, "with", with, 1)
  TIME_METHOD(prototype, "until", until, 1)
  TIME_METHOD(prototype, "since", since, 1)
  TIME_METHOD(prototype, "round", round, 1)
  TIME_METHOD(prototype, "equals", equals, 1)
  TIME_METHOD(prototype, "toString", to_string, 0)
  TIME_METHOD(prototype, "toJSON", to_json, 0)
  TIME_METHOD(prototype, "valueOf", value_of, 0)
#undef TIME_METHOD
#define TIME_FIELD(name, max)                                                  \
  builtin_getter(prototype, ascii(#name), temporal_time_get_##name,            \
                 "get " #name);
  TIME_FIELDS(TIME_FIELD)
#undef TIME_FIELD
}

#undef TIME_NATIVE
#undef TIME_FIELDS
