// Included after the native number formatter and parts writer.
typedef char *(*intl_number_locale_config)(const char *const *, size_t,
                                           const char *, char **);
typedef int32_t (*intl_currency_digits)(const uint16_t *);

typedef struct {
  int style, currency_display, accounting, unit_display;
  int notation, compact_display, grouping, sign;
  intl_digit_options digits;
  uint16_t currency[4];
  char unit[40];
} intl_number_settings;

static const char *const intl_number_styles[] = {"decimal", "percent",
                                                 "currency", "unit"};

static const char *const intl_number_currency_displays[] = {
    "symbol", "narrowSymbol", "code", "name"};
static const char *const intl_number_currency_signs[] = {"standard",
                                                         "accounting"};
static const char *const intl_number_unit_displays[] = {"short", "narrow",
                                                        "long"};
static const char *const intl_number_notations[] = {"standard", "scientific",
                                                    "engineering", "compact"};
static const char *const intl_number_compact_displays[] = {"short", "long"};
static const char *const intl_number_sign_displays[] = {
    "auto", "always", "never", "exceptZero", "negative"};

enum {
  INTL_NUMBER_DECIMAL,
  INTL_NUMBER_PERCENT,
  INTL_NUMBER_CURRENCY,
  INTL_NUMBER_UNIT
};

static tsstr *intl_optional_option_text(tsv options, const char *key,
                                        bool *ok) {
  tsv value = intl_get_option(options, key);
  if (value == TSV_UNDEFINED)
    return NULL;
  tsstr *text = value == TSV_EXCEPTION ? NULL : to_string(value);
  *ok = text != NULL;
  return text;
}

static bool intl_read_currency(tsv options, int style, uint16_t currency[4]) {
  bool ok = true;
  tsstr *text = intl_optional_option_text(options, "currency", &ok);
  if (!ok)
    return false;
  if (!text) {
    if (style != INTL_NUMBER_CURRENCY)
      return true;
    type_error("Currency code is required with currency style.");
    return false;
  }
  if (text->len == 3) {
    size_t i = 0;
    for (; i < 3; ++i) {
      uint16_t letter = text->units[i] | 0x20;
      if (letter < 'a' || letter > 'z')
        break;
      currency[i] = letter - ('a' - 'A');
    }
    if (i == 3) {
      currency[3] = 0;
      return true;
    }
  }
  tsstr *message = str_concat(ascii("Invalid currency code : "), text);
  if (message)
    throw_boxed_error(RANGE_ERROR, from_str(message));
  return false;
}

static bool intl_sanctioned_unit(const char *text, size_t length) {
  static const char *const units[] = {
#define TSLLVM_INTL_UNIT(unit) unit,
#include "../abi/tsllvm_intl_units.def"
  };
  for (size_t i = 0; i < sizeof units / sizeof *units; ++i)
    if (strlen(units[i]) == length && memcmp(text, units[i], length) == 0)
      return true;
  return false;
}

static bool intl_unit_identifier(tsstr *text, char *unit, size_t capacity) {
  if (text->len >= capacity)
    return false;
  for (size_t i = 0; i < text->len; ++i) {
    uint16_t ch = text->units[i];
    if (!(ch == '-' || (ch >= 'a' && ch <= 'z')))
      return false;
    unit[i] = (char)ch;
  }
  unit[text->len] = 0;
  const char *divider = strstr(unit, "-per-");
  if (divider)
    return intl_sanctioned_unit(unit, (size_t)(divider - unit)) &&
           intl_sanctioned_unit(divider + 5, strlen(divider + 5));
  return intl_sanctioned_unit(unit, text->len);
}

static bool intl_read_unit(tsv options, int style, char *unit,
                           size_t capacity) {
  bool ok = true;
  tsstr *text = intl_optional_option_text(options, "unit", &ok);
  if (!ok)
    return false;
  if (!text && style != INTL_NUMBER_UNIT)
    return true;
  if (text && intl_unit_identifier(text, unit, capacity))
    return true;
  tsstr *message =
      str_concat(ascii("Invalid unit argument for Intl.NumberFormat() '"),
                 text ? text : ascii(""));
  if (message)
    message = str_concat(message, ascii("'"));
  if (message)
    throw_boxed_error(text ? RANGE_ERROR : TYPE_ERROR, from_str(message));
  return false;
}

static int intl_read_grouping(tsv options, const char *service, bool compact) {
  int fallback = compact ? 2 : 1;
  tsv value = intl_get_option(options, "useGrouping");
  if (value == TSV_EXCEPTION)
    return -1;
  if (value == TSV_UNDEFINED)
    return fallback;
  if (value == TSV_TRUE)
    return 3;
  if (!truthy(value))
    return 0;
  tsstr *text = to_string(value);
  if (!text)
    return -1;
  if (str_eq(text, ascii("true")) || str_eq(text, ascii("false")))
    return fallback;
  if (str_eq(text, ascii("min2")))
    return 2;
  if (str_eq(text, ascii("auto")))
    return 1;
  if (str_eq(text, ascii("always")))
    return 3;
  intl_invalid_option(service, "useGrouping", text);
  return -1;
}

static tsv intl_number_skeleton(tsv options, const char *service,
                                intl_currency_digits currency_size,
                                intl_number_settings *settings) {
  int style = intl_string_option(options, service, "style", intl_number_styles,
                                 4, INTL_NUMBER_DECIMAL);
  uint16_t currency[4] = {0};
  if (style < 0 || !intl_read_currency(options, style, currency))
    return TSV_EXCEPTION;
  int currency_display = intl_string_option(
      options, service, "currencyDisplay", intl_number_currency_displays, 4, 0);
  if (currency_display < 0)
    return TSV_EXCEPTION;
  int accounting = intl_string_option(options, service, "currencySign",
                                      intl_number_currency_signs, 2, 0);
  char unit[40] = {0};
  if (accounting < 0 || !intl_read_unit(options, style, unit, sizeof unit))
    return TSV_EXCEPTION;
  int unit_display = intl_string_option(options, service, "unitDisplay",
                                        intl_number_unit_displays, 3, 0);
  if (unit_display < 0)
    return TSV_EXCEPTION;
  int notation = intl_string_option(options, service, "notation",
                                    intl_number_notations, 4, 0);
  if (notation < 0)
    return TSV_EXCEPTION;
  bool compact = notation == 3;
  int minimum = 0, maximum = style == INTL_NUMBER_PERCENT ? 0 : 3;
  if (style == INTL_NUMBER_CURRENCY && notation == 0)
    minimum = maximum = currency_size(currency);
  intl_digit_options digits = {0};
  if (!intl_read_digits(options, service, minimum, maximum, compact, &digits))
    return TSV_EXCEPTION;
  int compact_display = intl_string_option(options, service, "compactDisplay",
                                           intl_number_compact_displays, 2, 0);
  if (compact_display < 0)
    return TSV_EXCEPTION;
  int grouping = intl_read_grouping(options, service, compact);
  if (grouping < 0)
    return TSV_EXCEPTION;
  int sign = intl_string_option(options, service, "signDisplay",
                                intl_number_sign_displays, 5, 0);
  if (sign < 0)
    return TSV_EXCEPTION;

  if (settings) {
    *settings = (intl_number_settings){.style = style,
                                       .currency_display = currency_display,
                                       .accounting = accounting && sign != 2,
                                       .unit_display = unit_display,
                                       .notation = notation,
                                       .compact_display = compact_display,
                                       .grouping = grouping,
                                       .sign = sign,
                                       .digits = digits};
    memcpy(settings->currency, currency, sizeof currency);
    memcpy(settings->unit, unit, sizeof unit);
  }

  const char *width = "";
  char measure[48] = {0};
  if (style == INTL_NUMBER_CURRENCY) {
    static const char *const widths[] = {"", " unit-width-narrow",
                                         " unit-width-iso-code",
                                         " unit-width-full-name"};
    width = widths[currency_display];
    snprintf(measure, sizeof measure, "currency/%c%c%c ", currency[0],
             currency[1], currency[2]);
  } else if (style == INTL_NUMBER_UNIT) {
    static const char *const widths[] = {"", " unit-width-narrow",
                                         " unit-width-full-name"};
    width = widths[unit_display];
    // A percent numerator appears by itself in Node's short and narrow units.
    const char *display =
        unit_display != 2 && strncmp(unit, "percent-per-", 12) == 0 ? "percent"
                                                                    : unit;
    snprintf(measure, sizeof measure, "unit/%s ", display);
  } else if (style == INTL_NUMBER_PERCENT) {
    memcpy(measure, "percent scale/100 ", sizeof "percent scale/100 ");
  }
  static const char *const grouping_tokens[] = {" group-off", "", " group-min2",
                                                " group-on-aligned"};
  static const char *const notation_tokens[] = {
      "", " scientific", " engineering", " compact-short", " compact-long"};
  static const char *const sign_tokens[2][5] = {
      {"", " sign-always", " sign-never", " sign-except-zero",
       " sign-negative"},
      {" sign-accounting", " sign-accounting-always", " sign-never",
       " sign-accounting-except-zero", " sign-accounting-negative"}};
  char precision[INTL_DIGITS_SKELETON_CAPACITY];
  if (!intl_digits_skeleton(&digits, precision))
    return range_error("ICU error");
  char skeleton[384];
  int length =
      snprintf(skeleton, sizeof skeleton, "%s%s%s%s%s%s", measure, precision,
               width, grouping_tokens[grouping],
               sign_tokens[style == INTL_NUMBER_CURRENCY && accounting][sign],
               notation_tokens[notation + (compact && compact_display)]);
  if (length < 0 || (size_t)length >= sizeof skeleton)
    return range_error("ICU error");
  return from_str(str_from_ascii(skeleton, (size_t)length));
}

static tsv configure_intl_number(intl_canonicalizer canonicalize,
                                 intl_number_locale_config resolve,
                                 intl_currency_digits currency_size,
                                 const char *service, tsv locales, tsv options,
                                 tsv *skeleton, tsv *public_locale,
                                 intl_number_settings *settings) {
  intl_locale_list list = {0};
  if (!gather_locales(canonicalize, locales, &list)) {
    free_locale_list(&list);
    return TSV_EXCEPTION;
  }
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
  *skeleton = intl_number_skeleton(object, service, currency_size, settings);
  tsv result = *skeleton == TSV_EXCEPTION
                   ? TSV_EXCEPTION
                   : from_str(str_from_ascii(locale, strlen(locale)));
  free(locale);
  if (public_locale && result != TSV_EXCEPTION)
    *public_locale = from_str(str_from_ascii(public_tag, strlen(public_tag)));
  free(public_tag);
  return result;
}

tsv tsllvm_rt_intl_number_configure(intl_canonicalizer canonicalize,
                                    intl_number_locale_config resolve,
                                    intl_currency_digits currency_size,
                                    const char *service, tsv locales,
                                    tsv options, tsv *skeleton,
                                    tsv *public_locale) {
  return configure_intl_number(canonicalize, resolve, currency_size, service,
                               locales, options, skeleton, public_locale, NULL);
}

tsv tsllvm_rt_intl_number_configured(intl_localized_number_format format,
                                     tsv locale, tsv skeleton, tsv value) {
  char *options = copy_intl_locale(skeleton);
  if (!options)
    return range_error("ICU error");
  tsv result = tsllvm_rt_intl_number_at_locale(format, locale, options, value);
  free(options);
  return result;
}

tsv tsllvm_rt_intl_number_parts_configured(intl_number_locale_parts_fn format,
                                           tsv locale, tsv skeleton,
                                           tsv value) {
  char *options = copy_intl_locale(skeleton);
  if (!options)
    return range_error("ICU error");
  tsv result =
      tsllvm_rt_intl_number_parts_at_locale(format, locale, options, value);
  free(options);
  return result;
}
