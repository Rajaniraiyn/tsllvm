// Included by tsllvm_rt.c after the ordinary object and coercion operations.
#include "Duration.h"

#define DURATION_FIELDS(FIELD)                                                 \
  FIELD(years)                                                                 \
  FIELD(months)                                                                \
  FIELD(weeks)                                                                 \
  FIELD(days)                                                                  \
  FIELD(hours)                                                                 \
  FIELD(minutes)                                                               \
  FIELD(seconds)                                                               \
  FIELD(milliseconds)                                                          \
  FIELD(microseconds)                                                          \
  FIELD(nanoseconds)

typedef enum {
#define DURATION_FIELD(name) DURATION_##name,
  DURATION_FIELDS(DURATION_FIELD)
#undef DURATION_FIELD
      DURATION_FIELD_COUNT
} duration_field;

typedef struct {
  tsobject object;
  double fields[DURATION_FIELD_COUNT];
} tstemporal_duration;

static void init_temporal_duration(void);

STATIC_STR(temporal_duration_brand, "#Temporal.Duration")

static const tstemporal_duration *temporal_duration(tsv value) {
  if (!is_object(value) ||
      !find_private(as_object(value)->private_elements, TSV_UNDEFINED,
                    temporal_duration_brand()))
    return NULL;
  return (const tstemporal_duration *)as_object(value);
}

static const tstemporal_duration *require_temporal_duration(tsv receiver) {
  const tstemporal_duration *duration = temporal_duration(receiver);
  if (!duration)
    type_error("Temporal.Duration method called on incompatible receiver");
  return duration;
}

static bool temporal_duration_number(tsv value, double *result) {
  if (!numeric_value(value, result))
    return false;
  if (!isfinite(*result) || trunc(*result) != *result) {
    range_error("Duration fields must be finite integers");
    return false;
  }
  return true;
}

static Duration *temporal_duration_create_native(const double *fields) {
  for (size_t i = DURATION_years; i <= DURATION_milliseconds; i++) {
    if (fields[i] < -0x1p63 || fields[i] >= 0x1p63) {
      range_error("Invalid duration");
      return NULL;
    }
  }
  temporal_rs_Duration_try_new_result result = temporal_rs_Duration_try_new(
      (int64_t)fields[DURATION_years], (int64_t)fields[DURATION_months],
      (int64_t)fields[DURATION_weeks], (int64_t)fields[DURATION_days],
      (int64_t)fields[DURATION_hours], (int64_t)fields[DURATION_minutes],
      (int64_t)fields[DURATION_seconds], (int64_t)fields[DURATION_milliseconds],
      fields[DURATION_microseconds], fields[DURATION_nanoseconds]);
  if (!result.is_ok) {
    range_error("Invalid duration");
    return NULL;
  }
  return result.ok;
}

static void temporal_duration_read_native(const Duration *native_duration,
                                          double *fields) {
#define DURATION_FIELD(name)                                                   \
  fields[DURATION_##name] = temporal_rs_Duration_##name(native_duration);
  DURATION_FIELDS(DURATION_FIELD)
#undef DURATION_FIELD
}

static tsv temporal_duration_new(tsv prototype, const double *fields) {
  tstemporal_duration *duration =
      heap_alloc_layout(sizeof *duration, HEAP_OBJECT);
  *duration = (tstemporal_duration){
      .object = {.header = {0, 0, TSV_HEAP_OBJECT},
                 .properties = {.prototype = prototype}},
  };
  memcpy(duration->fields, fields, sizeof duration->fields);
  add_private(&duration->object.private_elements, TSV_UNDEFINED,
              temporal_duration_brand(), PRIVATE_FIELD, TSV_TRUE);
  tsv value = (uintptr_t)duration;
#if !TSV_USE_JSC
  value |= TSV_NANBOX_OBJECT;
#endif
  return value;
}

static tsv temporal_duration_take(Duration *native_duration) {
  double fields[DURATION_FIELD_COUNT];
  temporal_duration_read_native(native_duration, fields);
  temporal_rs_Duration_destroy(native_duration);
  return temporal_duration_new(REALM_STATE(temporal_duration_prototype),
                               fields);
}

#define DURATION_NATIVE(name)                                                  \
  static tsv temporal_duration_##name(                                         \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t count __attribute__((unused)), NATIVE_NEW_TARGET)

DURATION_NATIVE(call) {
  return type_error(
      "Class constructor Duration cannot be invoked without 'new'");
}

DURATION_NATIVE(construct) {
  double fields[DURATION_FIELD_COUNT] = {0};
  for (size_t i = 0; i < DURATION_FIELD_COUNT && i < count; i++)
    if (args[i] != TSV_UNDEFINED &&
        !temporal_duration_number(args[i], &fields[i]))
      return TSV_EXCEPTION;

  Duration *native_duration = temporal_duration_create_native(fields);
  if (!native_duration)
    return TSV_EXCEPTION;
  temporal_duration_read_native(native_duration, fields);
  temporal_rs_Duration_destroy(native_duration);
  tsv prototype = LAZY_CONSTRUCTOR_PROTOTYPE(
      new_target, temporal_duration_prototype, init_temporal_duration);
  return prototype == TSV_EXCEPTION ? prototype
                                    : temporal_duration_new(prototype, fields);
}

static bool temporal_duration_partial(tsv source, double *fields) {
  if (!is_object(source)) {
    type_error("Expected a duration property bag");
    return false;
  }
  // Temporal reads duration fields in lexicographic order.
  static const struct {
    const char *key;
    duration_field field;
  } properties[] = {
      {"days", DURATION_days},
      {"hours", DURATION_hours},
      {"microseconds", DURATION_microseconds},
      {"milliseconds", DURATION_milliseconds},
      {"minutes", DURATION_minutes},
      {"months", DURATION_months},
      {"nanoseconds", DURATION_nanoseconds},
      {"seconds", DURATION_seconds},
      {"weeks", DURATION_weeks},
      {"years", DURATION_years},
  };
  bool present = false;
  for (size_t i = 0; i < DURATION_FIELD_COUNT; i++) {
    tsv value = get_property(source, ascii(properties[i].key));
    if (value == TSV_EXCEPTION)
      return false;
    if (value == TSV_UNDEFINED)
      continue;
    if (!temporal_duration_number(value, &fields[properties[i].field]))
      return false;
    present = true;
  }
  if (!present)
    type_error("Expected at least one duration field");
  return present;
}

static Duration *to_temporal_duration(tsv value) {
  const tstemporal_duration *existing = temporal_duration(value);
  if (existing)
    return temporal_duration_create_native(existing->fields);
  if (is_str(value)) {
    tsstr *string = as_str(value);
    temporal_rs_Duration_from_utf16_result result =
        temporal_rs_Duration_from_utf16(
            (DiplomatString16View){string->units, string->len});
    if (result.is_ok)
      return result.ok;
    range_error("Invalid duration string");
    return NULL;
  }
  double fields[DURATION_FIELD_COUNT] = {0};
  return temporal_duration_partial(value, fields)
             ? temporal_duration_create_native(fields)
             : NULL;
}

DURATION_NATIVE(from) {
  Duration *duration = to_temporal_duration(tsllvm_rt_arg(args, count, 0));
  return duration ? temporal_duration_take(duration) : TSV_EXCEPTION;
}

#define DURATION_FIELD(name)                                                   \
  DURATION_NATIVE(get_##name) {                                                \
    const tstemporal_duration *duration = require_temporal_duration(receiver); \
    return duration ? from_d(duration->fields[DURATION_##name])                \
                    : TSV_EXCEPTION;                                           \
  }
DURATION_FIELDS(DURATION_FIELD)
#undef DURATION_FIELD

static int temporal_duration_sign(const tstemporal_duration *duration) {
  for (size_t i = 0; i < DURATION_FIELD_COUNT; i++) {
    double value = duration->fields[i];
    if (value != 0)
      return value < 0 ? -1 : 1;
  }
  return 0;
}

DURATION_NATIVE(get_sign) {
  const tstemporal_duration *duration = require_temporal_duration(receiver);
  return duration ? from_d(temporal_duration_sign(duration)) : TSV_EXCEPTION;
}

DURATION_NATIVE(get_blank) {
  const tstemporal_duration *duration = require_temporal_duration(receiver);
  return duration ? from_bool(temporal_duration_sign(duration) == 0)
                  : TSV_EXCEPTION;
}

DURATION_NATIVE(with) {
  const tstemporal_duration *duration = require_temporal_duration(receiver);
  if (!duration)
    return TSV_EXCEPTION;
  double fields[DURATION_FIELD_COUNT];
  memcpy(fields, duration->fields, sizeof fields);
  if (!temporal_duration_partial(tsllvm_rt_arg(args, count, 0), fields))
    return TSV_EXCEPTION;
  Duration *native_duration = temporal_duration_create_native(fields);
  return native_duration ? temporal_duration_take(native_duration)
                         : TSV_EXCEPTION;
}

DURATION_NATIVE(abs) {
  const tstemporal_duration *duration = require_temporal_duration(receiver);
  if (!duration)
    return TSV_EXCEPTION;
  double fields[DURATION_FIELD_COUNT];
  for (size_t i = 0; i < DURATION_FIELD_COUNT; i++)
    fields[i] = fabs(duration->fields[i]);
  return temporal_duration_new(REALM_STATE(temporal_duration_prototype),
                               fields);
}

DURATION_NATIVE(negated) {
  const tstemporal_duration *duration = require_temporal_duration(receiver);
  if (!duration)
    return TSV_EXCEPTION;
  double fields[DURATION_FIELD_COUNT];
  for (size_t i = 0; i < DURATION_FIELD_COUNT; i++)
    fields[i] = 0 - duration->fields[i];
  return temporal_duration_new(REALM_STATE(temporal_duration_prototype),
                               fields);
}

static tsv temporal_duration_arithmetic(tsv receiver, tsv input, bool minus) {
  const tstemporal_duration *duration = require_temporal_duration(receiver);
  if (!duration)
    return TSV_EXCEPTION;
  Duration *other = to_temporal_duration(input);
  if (!other)
    return TSV_EXCEPTION;
  Duration *left = temporal_duration_create_native(duration->fields);
  if (!left) {
    temporal_rs_Duration_destroy(other);
    return TSV_EXCEPTION;
  }
  Duration *result = NULL;
  if (minus) {
    temporal_rs_Duration_subtract_result difference =
        temporal_rs_Duration_subtract(left, other);
    if (difference.is_ok)
      result = difference.ok;
  } else {
    temporal_rs_Duration_add_result sum = temporal_rs_Duration_add(left, other);
    if (sum.is_ok)
      result = sum.ok;
  }
  temporal_rs_Duration_destroy(left);
  temporal_rs_Duration_destroy(other);
  return result ? temporal_duration_take(result)
                : range_error("Invalid duration arithmetic");
}

DURATION_NATIVE(add) {
  return temporal_duration_arithmetic(receiver, tsllvm_rt_arg(args, count, 0),
                                      false);
}

DURATION_NATIVE(subtract) {
  return temporal_duration_arithmetic(receiver, tsllvm_rt_arg(args, count, 0),
                                      true);
}

static bool temporal_duration_precision(tsv options,
                                        ToStringRoundingOptions *format) {
  static const char *const rounding_modes[] = {
      "ceil",      "floor",      "expand",    "trunc",    "halfCeil",
      "halfFloor", "halfExpand", "halfTrunc", "halfEven",
  };
  static const char *const units[] = {
      "nanosecond",  "microsecond",  "millisecond",  "second",
      "nanoseconds", "microseconds", "milliseconds", "seconds",
  };
  static const char service[] = "Temporal.Duration.prototype.toString";
  if (!is_object(options)) {
    type_error("Temporal.Duration options must be an object");
    return false;
  }
  tsv digits = get_property(options, ascii("fractionalSecondDigits"));
  if (digits == TSV_EXCEPTION)
    return false;
  if (is_num(digits)) {
    double value = to_d(digits);
    if (!(value >= 0 && floor(value) <= 9)) {
      range_error("fractionalSecondDigits must be between 0 and 9");
      return false;
    }
    format->precision.precision =
        (OptionU8){.ok = (uint8_t)value, .is_ok = true};
  } else if (digits != TSV_UNDEFINED) {
    tsstr *text = to_string(digits);
    if (!text)
      return false;
    if (!str_eq(text, ascii("auto"))) {
      intl_invalid_option(service, "fractionalSecondDigits", text);
      return false;
    }
  }
  int rounding = intl_string_option(options, service, "roundingMode",
                                    rounding_modes, 9, RoundingMode_Trunc);
  if (rounding < 0)
    return false;
  format->rounding_mode =
      (RoundingMode_option){.ok = (RoundingMode)rounding, .is_ok = true};
  int unit = intl_string_option(options, service, "smallestUnit", units, 8, 8);
  if (unit < 0)
    return false;
  if (unit < 8)
    format->smallest_unit =
        (Unit_option){.ok = (Unit)(Unit_Nanosecond + unit % 4), .is_ok = true};
  return true;
}

static tsv temporal_duration_string(tsv receiver, tsv options) {
  const tstemporal_duration *duration = require_temporal_duration(receiver);
  if (!duration)
    return TSV_EXCEPTION;
  ToStringRoundingOptions format = {0};
  if (options != TSV_UNDEFINED &&
      !temporal_duration_precision(options, &format))
    return TSV_EXCEPTION;
  Duration *native_duration = temporal_duration_create_native(duration->fields);
  if (!native_duration)
    return TSV_EXCEPTION;
  DiplomatWrite *write = diplomat_buffer_write_create(64);
  temporal_rs_Duration_to_string_result result =
      temporal_rs_Duration_to_string(native_duration, format, write);
  temporal_rs_Duration_destroy(native_duration);
  tsv value =
      result.is_ok
          ? from_str(str_from_ascii(diplomat_buffer_write_get_bytes(write),
                                    diplomat_buffer_write_len(write)))
          : range_error("Invalid duration formatting options");
  diplomat_buffer_write_destroy(write);
  return value;
}

DURATION_NATIVE(to_string) {
  return temporal_duration_string(receiver, tsllvm_rt_arg(args, count, 0));
}

DURATION_NATIVE(to_json) {
  return temporal_duration_string(receiver, TSV_UNDEFINED);
}

DURATION_NATIVE(value_of) {
  return type_error("Cannot convert Temporal.Duration to a primitive");
}

static void init_temporal_duration(void) {
  if (REALM_STATE(temporal_duration_constructor))
    return;
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  tsv constructor =
      builtin_constructor(temporal_duration_call, temporal_duration_construct,
                          "Duration", 0, prototype);
  REALM_STATE(temporal_duration_constructor) = constructor;
  REALM_STATE(temporal_duration_prototype) = prototype;
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("Temporal.Duration")), CONFIGURABLE);
  define(as_object(constructor), ascii("from"),
         native(temporal_duration_from, "from", 1), WRITABLE | CONFIGURABLE);
#define DURATION_GETTER(name)                                                  \
  builtin_getter(prototype, ascii(#name), temporal_duration_get_##name,        \
                 "get " #name);
  DURATION_FIELDS(DURATION_GETTER)
  DURATION_GETTER(sign)
  DURATION_GETTER(blank)
#undef DURATION_GETTER
#define DURATION_METHOD(name, callback, length)                                \
  define(as_object(prototype), ascii(name),                                    \
         native(temporal_duration_##callback, name, length),                   \
         WRITABLE | CONFIGURABLE);
  DURATION_METHOD("with", with, 1)
  DURATION_METHOD("abs", abs, 0)
  DURATION_METHOD("negated", negated, 0)
  DURATION_METHOD("add", add, 1)
  DURATION_METHOD("subtract", subtract, 1)
  DURATION_METHOD("toString", to_string, 0)
  DURATION_METHOD("toJSON", to_json, 0)
  DURATION_METHOD("valueOf", value_of, 0)
#undef DURATION_METHOD
}

#undef DURATION_NATIVE
#undef DURATION_FIELDS
