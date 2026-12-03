#include "Instant.h"
#include "Provider.h"
#include "TimeZone.h"

typedef struct {
  tsobject object;
  I128Nanoseconds epoch;
} tstemporal_instant;

// The C API uses the upper bit for the sign and the other bits for magnitude.
#define TEMPORAL_EPOCH_SIGN (UINT64_C(1) << 63)

STATIC_STR(temporal_instant_brand, "#Temporal.Instant")

static void init_temporal_instant(void);

static const tstemporal_instant *temporal_instant(tsv value) {
  if (!is_object(value) ||
      !find_private(as_object(value)->private_elements, TSV_UNDEFINED,
                    temporal_instant_brand()))
    return NULL;
  return (const tstemporal_instant *)as_object(value);
}

static const tstemporal_instant *require_temporal_instant(tsv value) {
  const tstemporal_instant *instant = temporal_instant(value);
  if (!instant)
    type_error("Temporal.Instant method called on incompatible receiver");
  return instant;
}

static Instant *temporal_instant_native(I128Nanoseconds epoch) {
  temporal_rs_Instant_try_new_result result =
      temporal_rs_Instant_try_new(epoch);
  if (result.is_ok)
    return result.ok;
  range_error("Invalid epoch nanoseconds");
  return NULL;
}

static tsv temporal_instant_new(tsv prototype, I128Nanoseconds epoch) {
  tstemporal_instant *instant = heap_alloc_layout(sizeof *instant, HEAP_OBJECT);
  *instant = (tstemporal_instant){
      .object = {.header = {0, 0, TSV_HEAP_OBJECT},
                 .properties = {.prototype = prototype}},
      .epoch = epoch,
  };
  add_private(&instant->object.private_elements, TSV_UNDEFINED,
              temporal_instant_brand(), PRIVATE_FIELD, TSV_TRUE);
  tsv value = (uintptr_t)instant;
#if !TSV_USE_JSC
  value |= TSV_NANBOX_OBJECT;
#endif
  return value;
}

static tsv temporal_instant_take(Instant *instant) {
  I128Nanoseconds epoch = temporal_rs_Instant_epoch_nanoseconds(instant);
  temporal_rs_Instant_destroy(instant);
  return temporal_instant_new(REALM_STATE(temporal_instant_prototype), epoch);
}

static Instant *to_temporal_instant(tsv value) {
  const tstemporal_instant *existing = temporal_instant(value);
  if (existing)
    return temporal_instant_native(existing->epoch);
  if (is_object(value))
    value = object_to_primitive(value, true, false);
  if (value == TSV_EXCEPTION)
    return NULL;
  if (!is_str(value)) {
    type_error("Expected a Temporal.Instant or an instant string");
    return NULL;
  }
  tsstr *text = as_str(value);
  temporal_rs_Instant_from_utf16_result result = temporal_rs_Instant_from_utf16(
      (DiplomatString16View){text->units, text->len});
  if (result.is_ok)
    return result.ok;
  range_error("Invalid instant string");
  return NULL;
}

#define INSTANT_NATIVE(name)                                                   \
  static tsv temporal_instant_##name(                                          \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t count __attribute__((unused)), NATIVE_NEW_TARGET)

INSTANT_NATIVE(call) {
  return type_error(
      "Class constructor Instant cannot be invoked without 'new'");
}

static Instant *instant_from_nanoseconds(tsv input) {
  tsv value = bigint_convert(input, false);
  if (value == TSV_EXCEPTION)
    return NULL;
  uint32_t scratch[2];
  bigview integer = bigint_view(value, scratch);
  // Valid epoch nanoseconds fit in 73 magnitude bits.
  if (integer.count > 3) {
    range_error("Invalid epoch nanoseconds");
    return NULL;
  }
  return temporal_instant_native((I128Nanoseconds){
      .high =
          big_digit(integer, 2) | (integer.negative ? TEMPORAL_EPOCH_SIGN : 0),
      .low = big_low_magnitude(integer),
  });
}

INSTANT_NATIVE(construct) {
  Instant *instant = instant_from_nanoseconds(tsllvm_rt_arg(args, count, 0));
  if (!instant)
    return TSV_EXCEPTION;
  I128Nanoseconds epoch = temporal_rs_Instant_epoch_nanoseconds(instant);
  temporal_rs_Instant_destroy(instant);
  tsv prototype = LAZY_CONSTRUCTOR_PROTOTYPE(
      new_target, temporal_instant_prototype, init_temporal_instant);
  return prototype == TSV_EXCEPTION ? prototype
                                    : temporal_instant_new(prototype, epoch);
}

INSTANT_NATIVE(from_epoch_nanoseconds) {
  Instant *instant = instant_from_nanoseconds(tsllvm_rt_arg(args, count, 0));
  return instant ? temporal_instant_take(instant) : TSV_EXCEPTION;
}

INSTANT_NATIVE(from) {
  Instant *instant = to_temporal_instant(tsllvm_rt_arg(args, count, 0));
  return instant ? temporal_instant_take(instant) : TSV_EXCEPTION;
}

INSTANT_NATIVE(from_epoch_milliseconds) {
  double value;
  if (!numeric_value(tsllvm_rt_arg(args, count, 0), &value))
    return TSV_EXCEPTION;
  if (!(fabs(value) <= 8640000000000000.0 && value == trunc(value)))
    return range_error("Invalid epoch milliseconds");
  temporal_rs_Instant_from_epoch_milliseconds_result result =
      temporal_rs_Instant_from_epoch_milliseconds((int64_t)value);
  return result.is_ok ? temporal_instant_take(result.ok)
                      : range_error("Invalid epoch milliseconds");
}

INSTANT_NATIVE(get_epoch_nanoseconds) {
  const tstemporal_instant *instant = require_temporal_instant(receiver);
  if (!instant)
    return TSV_EXCEPTION;
  I128Nanoseconds epoch = instant->epoch;
  uint32_t digits[] = {epoch.low, epoch.low >> 32, epoch.high};
  return big_box(digits, 3, (epoch.high & TEMPORAL_EPOCH_SIGN) != 0);
}

INSTANT_NATIVE(get_epoch_milliseconds) {
  const tstemporal_instant *instant = require_temporal_instant(receiver);
  if (!instant)
    return TSV_EXCEPTION;
  Instant *native_instant = temporal_instant_native(instant->epoch);
  if (!native_instant)
    return TSV_EXCEPTION;
  int64_t milliseconds = temporal_rs_Instant_epoch_milliseconds(native_instant);
  temporal_rs_Instant_destroy(native_instant);
  return from_d((double)milliseconds);
}

INSTANT_NATIVE(compare) {
  Instant *left = to_temporal_instant(tsllvm_rt_arg(args, count, 0));
  if (!left)
    return TSV_EXCEPTION;
  Instant *right = to_temporal_instant(tsllvm_rt_arg(args, count, 1));
  tsv result =
      right ? from_d(temporal_rs_Instant_compare(left, right)) : TSV_EXCEPTION;
  temporal_rs_Instant_destroy(left);
  if (right)
    temporal_rs_Instant_destroy(right);
  return result;
}

INSTANT_NATIVE(equals) {
  const tstemporal_instant *instant = require_temporal_instant(receiver);
  if (!instant)
    return TSV_EXCEPTION;
  I128Nanoseconds epoch = instant->epoch;
  Instant *other = to_temporal_instant(tsllvm_rt_arg(args, count, 0));
  if (!other)
    return TSV_EXCEPTION;
  I128Nanoseconds other_epoch = temporal_rs_Instant_epoch_nanoseconds(other);
  temporal_rs_Instant_destroy(other);
  return from_bool(epoch.high == other_epoch.high &&
                   epoch.low == other_epoch.low);
}

static tsv temporal_instant_arithmetic(tsv receiver, tsv input, bool subtract) {
  const tstemporal_instant *instant = require_temporal_instant(receiver);
  if (!instant)
    return TSV_EXCEPTION;
  Instant *left = temporal_instant_native(instant->epoch);
  if (!left)
    return TSV_EXCEPTION;
  Duration *duration = to_temporal_duration(input);
  if (!duration) {
    temporal_rs_Instant_destroy(left);
    return TSV_EXCEPTION;
  }
  Instant *result = NULL;
  if (subtract) {
    temporal_rs_Instant_subtract_result difference =
        temporal_rs_Instant_subtract(left, duration);
    if (difference.is_ok)
      result = difference.ok;
  } else {
    temporal_rs_Instant_add_result sum =
        temporal_rs_Instant_add(left, duration);
    if (sum.is_ok)
      result = sum.ok;
  }
  temporal_rs_Duration_destroy(duration);
  temporal_rs_Instant_destroy(left);
  return result ? temporal_instant_take(result)
                : range_error("Invalid instant arithmetic");
}

INSTANT_NATIVE(add) {
  return temporal_instant_arithmetic(receiver, tsllvm_rt_arg(args, count, 0),
                                     false);
}

INSTANT_NATIVE(subtract) {
  return temporal_instant_arithmetic(receiver, tsllvm_rt_arg(args, count, 0),
                                     true);
}

static bool temporal_instant_difference_options(tsv options,
                                                DifferenceSettings *settings) {
  if (options == TSV_UNDEFINED)
    return true;
  if (!is_object(options)) {
    type_error("Temporal.Instant options must be an object");
    return false;
  }
  const char *service = "Temporal.Instant";
  return temporal_unit(intl_get_option(options, "largestUnit"), service,
                       "largestUnit", true, false, &settings->largest_unit) &&
         temporal_rounding_increment(options, &settings->increment) &&
         temporal_rounding_mode(options, service, RoundingMode_Trunc,
                                &settings->rounding_mode) &&
         temporal_unit(intl_get_option(options, "smallestUnit"), service,
                       "smallestUnit", false, false, &settings->smallest_unit);
}

static tsv temporal_instant_difference(tsv receiver, tsv input, tsv options,
                                       bool since) {
  const tstemporal_instant *instant = require_temporal_instant(receiver);
  if (!instant)
    return TSV_EXCEPTION;
  Instant *left = temporal_instant_native(instant->epoch);
  if (!left)
    return TSV_EXCEPTION;
  Instant *right = to_temporal_instant(input);
  DifferenceSettings settings = {0};
  Duration *result = NULL;
  if (right && temporal_instant_difference_options(options, &settings)) {
    if (since) {
      temporal_rs_Instant_since_result difference =
          temporal_rs_Instant_since(left, right, settings);
      if (difference.is_ok)
        result = difference.ok;
    } else {
      temporal_rs_Instant_until_result difference =
          temporal_rs_Instant_until(left, right, settings);
      if (difference.is_ok)
        result = difference.ok;
    }
    if (!result)
      range_error("Invalid instant difference");
  }
  temporal_rs_Instant_destroy(left);
  if (right)
    temporal_rs_Instant_destroy(right);
  return result ? temporal_duration_take(result) : TSV_EXCEPTION;
}

INSTANT_NATIVE(until) {
  return temporal_instant_difference(receiver, tsllvm_rt_arg(args, count, 0),
                                     tsllvm_rt_arg(args, count, 1), false);
}

INSTANT_NATIVE(since) {
  return temporal_instant_difference(receiver, tsllvm_rt_arg(args, count, 0),
                                     tsllvm_rt_arg(args, count, 1), true);
}

INSTANT_NATIVE(round) {
  const tstemporal_instant *instant = require_temporal_instant(receiver);
  if (!instant)
    return TSV_EXCEPTION;
  I128Nanoseconds epoch = instant->epoch;
  tsv input = tsllvm_rt_arg(args, count, 0);
  const char *service = "Temporal.Instant.prototype.round";
  RoundingOptions options = {0};
  tsv unit = input;
  if (!is_str(input)) {
    if (!is_object(input))
      return type_error("Temporal.Instant.round requires a unit or options");
    if (!temporal_rounding_increment(input, &options.increment) ||
        !temporal_rounding_mode(input, service, RoundingMode_HalfExpand,
                                &options.rounding_mode))
      return TSV_EXCEPTION;
    unit = intl_get_option(input, "smallestUnit");
  }
  if (!temporal_unit(unit, service, "smallestUnit", false, true,
                     &options.smallest_unit))
    return TSV_EXCEPTION;

  Instant *native_instant = temporal_instant_native(epoch);
  if (!native_instant)
    return TSV_EXCEPTION;
  temporal_rs_Instant_round_result result =
      temporal_rs_Instant_round(native_instant, options);
  temporal_rs_Instant_destroy(native_instant);
  return result.is_ok ? temporal_instant_take(result.ok)
                      : range_error("Invalid instant rounding options");
}

static tsv temporal_instant_string(tsv receiver, tsv options) {
  const tstemporal_instant *instant = require_temporal_instant(receiver);
  if (!instant)
    return TSV_EXCEPTION;
  I128Nanoseconds epoch = instant->epoch;
  const char *service = "Temporal.Instant.prototype.toString";
  ToStringRoundingOptions format = {0};
  if (options != TSV_UNDEFINED && !is_object(options))
    return type_error("Temporal.Instant options must be an object");
  if (!temporal_fractional_digits(options, service, &format.precision) ||
      !temporal_rounding_mode(options, service, RoundingMode_Trunc,
                              &format.rounding_mode) ||
      !temporal_unit(intl_get_option(options, "smallestUnit"), service,
                     "smallestUnit", false, false, &format.smallest_unit))
    return TSV_EXCEPTION;
  tsv time_zone = intl_get_option(options, "timeZone");
  if (time_zone == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  if (format.smallest_unit.is_ok && format.smallest_unit.ok > Unit_Minute)
    return range_error("Invalid instant string precision");
  if (time_zone != TSV_UNDEFINED && !is_str(time_zone))
    return type_error("Expected a time zone string");

  Provider *provider = temporal_rs_Provider_empty();
  TimeZone_option zone = {0};
  if (time_zone != TSV_UNDEFINED) {
    size_t length;
    uint8_t *bytes = node_buffer_encode_alloc(as_str(time_zone),
                                              NODE_ENCODING_UTF8, &length);
    temporal_rs_TimeZone_try_from_str_with_provider_result parsed =
        temporal_rs_TimeZone_try_from_str_with_provider(
            (DiplomatStringView){(const char *)bytes, length}, provider);
    if (!parsed.is_ok && length == 3 && (bytes[0] | 0x20) == 'u' &&
        (bytes[1] | 0x20) == 't' && (bytes[2] | 0x20) == 'c') {
      parsed.ok = temporal_rs_TimeZone_zero();
      parsed.is_ok = true;
    }
    free(bytes);
    if (!parsed.is_ok) {
      temporal_rs_Provider_destroy(provider);
      return range_error("Invalid or unsupported time zone");
    }
    zone = (TimeZone_option){.ok = parsed.ok, .is_ok = true};
  }

  Instant *native_instant = temporal_instant_native(epoch);
  if (!native_instant) {
    temporal_rs_Provider_destroy(provider);
    return TSV_EXCEPTION;
  }
  DiplomatWrite *write = diplomat_buffer_write_create(64);
  temporal_rs_Instant_to_ixdtf_string_with_provider_result result =
      temporal_rs_Instant_to_ixdtf_string_with_provider(
          native_instant, zone, format, provider, write);
  temporal_rs_Instant_destroy(native_instant);
  temporal_rs_Provider_destroy(provider);
  tsv value =
      result.is_ok
          ? from_str(str_from_ascii(diplomat_buffer_write_get_bytes(write),
                                    diplomat_buffer_write_len(write)))
          : range_error("Invalid instant formatting options");
  diplomat_buffer_write_destroy(write);
  return value;
}

INSTANT_NATIVE(to_string) {
  return temporal_instant_string(receiver, tsllvm_rt_arg(args, count, 0));
}

INSTANT_NATIVE(to_json) {
  return temporal_instant_string(receiver, TSV_UNDEFINED);
}

INSTANT_NATIVE(value_of) {
  return type_error("Cannot convert Temporal.Instant to a primitive");
}

static void init_temporal_instant(void) {
  if (REALM_STATE(temporal_instant_constructor))
    return;
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  tsv constructor =
      builtin_constructor(temporal_instant_call, temporal_instant_construct,
                          "Instant", 1, prototype);
  REALM_STATE(temporal_instant_constructor) = constructor;
  REALM_STATE(temporal_instant_prototype) = prototype;
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("Temporal.Instant")), CONFIGURABLE);
#define INSTANT_METHOD(owner, name, callback, length)                          \
  define(as_object(owner), ascii(name),                                        \
         native(temporal_instant_##callback, name, length),                    \
         WRITABLE | CONFIGURABLE);
  INSTANT_METHOD(constructor, "from", from, 1)
  INSTANT_METHOD(constructor, "fromEpochMilliseconds", from_epoch_milliseconds,
                 1)
  INSTANT_METHOD(constructor, "fromEpochNanoseconds", from_epoch_nanoseconds, 1)
  INSTANT_METHOD(constructor, "compare", compare, 2)
  INSTANT_METHOD(prototype, "add", add, 1)
  INSTANT_METHOD(prototype, "subtract", subtract, 1)
  INSTANT_METHOD(prototype, "until", until, 1)
  INSTANT_METHOD(prototype, "since", since, 1)
  INSTANT_METHOD(prototype, "round", round, 1)
  INSTANT_METHOD(prototype, "equals", equals, 1)
  INSTANT_METHOD(prototype, "toString", to_string, 0)
  INSTANT_METHOD(prototype, "toJSON", to_json, 0)
  INSTANT_METHOD(prototype, "valueOf", value_of, 0)
#undef INSTANT_METHOD
  builtin_getter(prototype, ascii("epochMilliseconds"),
                 temporal_instant_get_epoch_milliseconds,
                 "get epochMilliseconds");
  builtin_getter(prototype, ascii("epochNanoseconds"),
                 temporal_instant_get_epoch_nanoseconds,
                 "get epochNanoseconds");
}

#undef INSTANT_NATIVE
#undef TEMPORAL_EPOCH_SIGN
