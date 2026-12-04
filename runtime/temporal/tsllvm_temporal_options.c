#include "ToStringRoundingOptions.h"

static bool temporal_fractional_digits(tsv options, const char *service,
                                       Precision *precision) {
  tsv digits = intl_get_option(options, "fractionalSecondDigits");
  if (digits == TSV_EXCEPTION)
    return false;
  if (digits == TSV_UNDEFINED)
    return true;
  if (is_num(digits)) {
    double value = to_d(digits);
    if (!(value >= 0 && floor(value) <= 9)) {
      range_error("fractionalSecondDigits must be between 0 and 9");
      return false;
    }
    precision->precision = (OptionU8){.ok = (uint8_t)value, .is_ok = true};
    return true;
  }
  tsstr *text = to_string(digits);
  if (!text)
    return false;
  if (str_eq(text, ascii("auto")))
    return true;
  intl_invalid_option(service, "fractionalSecondDigits", text);
  return false;
}

static bool temporal_rounding_mode(tsv options, const char *service,
                                   RoundingMode fallback,
                                   RoundingMode_option *mode) {
  static const char *const names[] = {
      "ceil",      "floor",      "expand",    "trunc",    "halfCeil",
      "halfFloor", "halfExpand", "halfTrunc", "halfEven",
  };
  int index = intl_string_option(options, service, "roundingMode", names,
                                 sizeof names / sizeof names[0], fallback);
  if (index < 0)
    return false;
  *mode = (RoundingMode_option){.ok = (RoundingMode)index, .is_ok = true};
  return true;
}

static bool temporal_unit(tsv value, const char *service, const char *property,
                          bool allow_auto, bool required, Unit_option *unit) {
  if (value == TSV_EXCEPTION)
    return false;
  if (value == TSV_UNDEFINED) {
    if (required)
      type_error("smallestUnit is required");
    return !required;
  }
  tsstr *text = to_string(value);
  if (!text)
    return false;
  if (allow_auto && str_eq(text, ascii("auto")))
    return true;
  static const char *const singular[] = {
      "nanosecond", "microsecond", "millisecond", "second", "minute",
      "hour",       "day",         "week",        "month",  "year",
  };
  static const char *const plural[] = {
      "nanoseconds", "microseconds", "milliseconds", "seconds", "minutes",
      "hours",       "days",         "weeks",        "months",  "years",
  };
  for (size_t index = 0; index < sizeof singular / sizeof singular[0];
       index++) {
    if (str_eq(text, ascii(singular[index])) ||
        str_eq(text, ascii(plural[index]))) {
      *unit =
          (Unit_option){.ok = (Unit)(Unit_Nanosecond + index), .is_ok = true};
      return true;
    }
  }
  intl_invalid_option(service, property, text);
  return false;
}

static bool temporal_rounding_increment(tsv options, OptionU32 *increment) {
  tsv value = intl_get_option(options, "roundingIncrement");
  if (value == TSV_EXCEPTION)
    return false;
  if (value == TSV_UNDEFINED)
    return true;
  double number;
  if (!numeric_value(value, &number))
    return false;
  number = trunc(number);
  if (!(number >= 1 && number <= 1000000000)) {
    range_error("roundingIncrement is out of range");
    return false;
  }
  *increment = (OptionU32){.ok = (uint32_t)number, .is_ok = true};
  return true;
}
