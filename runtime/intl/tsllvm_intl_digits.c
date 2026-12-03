// Included after the shared Intl option conversions.
typedef struct {
  int width;
  int min_fraction;
  int max_fraction;
  int min_significant;
  int max_significant;
  int increment;
  int rounding;
  int priority;
  bool strip_integer_zeroes;
} intl_digit_options;

static const char *const intl_rounding_modes[] = {
    "ceil",      "floor",      "expand",    "trunc",   "halfCeil",
    "halfFloor", "halfExpand", "halfTrunc", "halfEven"};
static const char *const intl_icu_rounding_modes[] = {
    "ceiling",    "floor",   "up",        "down",     "half-ceiling",
    "half-floor", "half-up", "half-down", "half-even"};
static const char *const intl_rounding_priorities[] = {"auto", "morePrecision",
                                                       "lessPrecision"};

static int intl_digit_range_error(const char *property) {
  tsstr *message =
      str_concat(ascii(property), ascii(" value is out of range."));
  if (message)
    throw_boxed_error(RANGE_ERROR, from_str(message));
  return -1;
}

static int intl_digit_option(tsv value, const char *property, int minimum,
                             int maximum, int fallback) {
  if (value == TSV_UNDEFINED)
    return fallback;
  double digits;
  if (!numeric_value(value, &digits))
    return -1;
  if (!(digits >= minimum && digits <= maximum))
    return intl_digit_range_error(property);
  return (int)digits;
}

static bool intl_read_digits(tsv options, const char *service, int min_default,
                             int max_default, bool compact,
                             intl_digit_options *digits) {
  digits->width =
      intl_digit_option(intl_get_option(options, "minimumIntegerDigits"),
                        "minimumIntegerDigits", 1, 21, 1);
  if (digits->width < 0)
    return false;
  const char *const keys[] = {"minimumFractionDigits", "maximumFractionDigits",
                              "minimumSignificantDigits",
                              "maximumSignificantDigits"};
  tsv values[4];
  for (size_t i = 0; i < 4; ++i) {
    values[i] = intl_get_option(options, keys[i]);
    if (values[i] == TSV_EXCEPTION)
      return false;
  }
  digits->increment =
      intl_digit_option(intl_get_option(options, "roundingIncrement"),
                        "roundingIncrement", 1, 5000, 1);
  switch (digits->increment) {
  case 1:
  case 2:
  case 5:
  case 10:
  case 20:
  case 25:
  case 50:
  case 100:
  case 200:
  case 250:
  case 500:
  case 1000:
  case 2000:
  case 2500:
  case 5000:
    break;
  case -1:
    return false;
  default:
    intl_digit_range_error("roundingIncrement");
    return false;
  }
  digits->rounding = intl_string_option(options, service, "roundingMode",
                                        intl_rounding_modes, 9, 6);
  if (digits->rounding < 0)
    return false;
  digits->priority = intl_string_option(options, service, "roundingPriority",
                                        intl_rounding_priorities, 3, 0);
  if (digits->priority < 0)
    return false;
  static const char *const zeroes[] = {"auto", "stripIfInteger"};
  int trailing =
      intl_string_option(options, service, "trailingZeroDisplay", zeroes, 2, 0);
  if (trailing < 0)
    return false;
  digits->strip_integer_zeroes = trailing != 0;

  bool has_fraction = values[0] != TSV_UNDEFINED || values[1] != TSV_UNDEFINED;
  bool has_significant =
      values[2] != TSV_UNDEFINED || values[3] != TSV_UNDEFINED;
  bool use_significant = digits->priority != 0 || has_significant;
  bool use_fraction =
      digits->priority != 0 || (!use_significant && (has_fraction || !compact));
  if (use_significant) {
    digits->min_significant = intl_digit_option(values[2], keys[2], 1, 21, 1);
    if (digits->min_significant < 0)
      return false;
    digits->max_significant =
        intl_digit_option(values[3], keys[3], digits->min_significant, 21, 21);
    if (digits->max_significant < 0)
      return false;
  }
  digits->min_fraction = -1;
  if (use_fraction) {
    int minimum = intl_digit_option(values[0], keys[0], 0, 100, min_default);
    if (minimum < 0)
      return false;
    int maximum = intl_digit_option(values[1], keys[1], 0, 100, max_default);
    if (maximum < 0)
      return false;
    if (values[0] == TSV_UNDEFINED && maximum < minimum)
      minimum = maximum;
    if (values[1] == TSV_UNDEFINED && minimum > maximum)
      maximum = minimum;
    if (minimum > maximum) {
      intl_digit_range_error(keys[1]);
      return false;
    }
    digits->min_fraction = minimum;
    digits->max_fraction = maximum;
  }
  if (!use_fraction && !use_significant) {
    digits->min_fraction = digits->max_fraction = 0;
    digits->min_significant = 1;
    digits->max_significant = 2;
  }
  if (digits->increment != 1) {
    if (!use_fraction || use_significant) {
      type_error("RoundingType is not fractionDigits");
      return false;
    }
    if (digits->min_fraction != digits->max_fraction) {
      intl_digit_range_error(keys[1]);
      return false;
    }
  }
  return true;
}

// Fraction precision is bounded at 100 digits, significant precision at 21,
// and integer-width at 21. The caller provides room for 256 ASCII characters.
enum { INTL_DIGITS_SKELETON_CAPACITY = 256 };

static bool
intl_digits_skeleton(const intl_digit_options *digits,
                     char out[static INTL_DIGITS_SKELETON_CAPACITY]) {
  char *cursor = out;
  int min_frac = digits->min_fraction, max_frac = digits->max_fraction;
  if (digits->increment != 1) {
    const char prefix[] = "precision-increment/";
    memcpy(cursor, prefix, sizeof prefix - 1);
    cursor += sizeof prefix - 1;
    char increment[102];
    int length = snprintf(increment, sizeof increment, "%0*d", min_frac + 1,
                          digits->increment);
    int integer = length - min_frac;
    memcpy(cursor, increment, (size_t)integer);
    cursor += integer;
    if (min_frac) {
      *cursor++ = '.';
      memcpy(cursor, increment + integer, (size_t)min_frac);
      cursor += min_frac;
    }
  } else {
    if (min_frac >= 0) {
      if (!max_frac) {
        const char integer[] = "precision-integer";
        memcpy(cursor, integer, sizeof integer - 1);
        cursor += sizeof integer - 1;
      } else {
        *cursor++ = '.';
        memset(cursor, '0', (size_t)min_frac);
        cursor += min_frac;
        memset(cursor, '#', (size_t)(max_frac - min_frac));
        cursor += max_frac - min_frac;
      }
    }
    if (digits->min_significant) {
      if (min_frac >= 0)
        *cursor++ = '/';
      memset(cursor, '@', (size_t)digits->min_significant);
      cursor += digits->min_significant;
      int optional = digits->max_significant - digits->min_significant;
      memset(cursor, '#', (size_t)optional);
      cursor += optional;
      if (min_frac >= 0)
        *cursor++ = digits->priority == 2 ? 's' : 'r';
    }
  }
  if (digits->strip_integer_zeroes) {
    *cursor++ = '/';
    *cursor++ = 'w';
  }
  size_t remaining = INTL_DIGITS_SKELETON_CAPACITY - (size_t)(cursor - out);
  int rounded = snprintf(cursor, remaining, " rounding-mode-%s",
                         intl_icu_rounding_modes[digits->rounding]);
  if (rounded < 0 || (size_t)rounded >= remaining)
    return false;
  cursor += rounded;
  remaining -= (size_t)rounded;
  if (digits->width > 1) {
    const char integer_width[] = " integer-width/*";
    if (sizeof integer_width - 1 + (size_t)digits->width >= remaining)
      return false;
    memcpy(cursor, integer_width, sizeof integer_width - 1);
    cursor += sizeof integer_width - 1;
    memset(cursor, '0', (size_t)digits->width);
    cursor += digits->width;
  }
  *cursor = 0;
  return true;
}
