// Included after the shared Intl runtime digit and plural-result conversion.
typedef int32_t (*intl_plural_select_at_locale_fn)(const char *, const char *,
                                                   int32_t, double, uint16_t *);

typedef int32_t (*intl_plural_range_fn)(const char *, const char *, int32_t,
                                        double, double, uint16_t *);

typedef struct {
  int notation, compact_display;
  intl_digit_options digits;
} intl_plural_settings;

static const char plural_service[] = "Intl.PluralRules";
static const char *const plural_types[] = {"cardinal", "ordinal"};
static const char *const plural_notations[] = {"standard", "scientific",
                                               "engineering", "compact"};
static const char *const plural_compact_displays[] = {"short", "long"};

static tsv configure_intl_plural(intl_canonicalizer canonicalize,
                                 intl_locale_resolver resolve, tsv locales,
                                 tsv input, tsv *skeleton, tsv *ordinal,
                                 intl_plural_settings *settings) {
  intl_locale_list list = {0};
  if (!gather_locales(canonicalize, locales, &list)) {
    free_locale_list(&list);
    return TSV_EXCEPTION;
  }

  tsv options = intl_coerce_options(input, plural_service);
  int type = -1, notation = -1, compact_display = -1;
  if (options != TSV_EXCEPTION &&
      intl_validate_locale_matcher(options, plural_service))
    type =
        intl_string_option(options, plural_service, "type", plural_types, 2, 0);
  if (type >= 0)
    notation = intl_string_option(options, plural_service, "notation",
                                  plural_notations, 4, 0);
  if (notation >= 0)
    compact_display =
        intl_string_option(options, plural_service, "compactDisplay",
                           plural_compact_displays, 2, 0);
  char *locale = compact_display >= 0
                     ? resolve((const char *const *)list.tags, list.count)
                     : NULL;
  free_locale_list(&list);
  if (!locale)
    return compact_display < 0 ? TSV_EXCEPTION : range_error("ICU error");

  bool compact = notation == 3;
  intl_digit_options digits = {0};
  if (!intl_read_digits(options, plural_service, 0, 3, compact, &digits)) {
    free(locale);
    return TSV_EXCEPTION;
  }
  char precision[256], format[280];
  intl_digits_skeleton(&digits, precision);
  static const char *const tokens[] = {"", " scientific", " engineering",
                                       " compact-short", " compact-long"};
  int length = snprintf(format, sizeof format, "%s%s", precision,
                        tokens[notation + (compact && compact_display)]);
  if (length < 0 || (size_t)length >= sizeof format) {
    free(locale);
    return range_error("ICU error");
  }
  *skeleton = from_str(str_from_ascii(format, (size_t)length));
  *ordinal = from_d(type);
  if (settings)
    *settings = (intl_plural_settings){notation, compact_display, digits};
  tsv result = from_str(str_from_ascii(locale, strlen(locale)));
  free(locale);
  return result;
}

tsv tsllvm_rt_intl_plural_configure(intl_canonicalizer canonicalize,
                                    intl_locale_resolver resolve, tsv locales,
                                    tsv input, tsv *skeleton, tsv *ordinal) {
  return configure_intl_plural(canonicalize, resolve, locales, input, skeleton,
                               ordinal, NULL);
}

tsv tsllvm_rt_intl_plural_at_locale(intl_plural_select_at_locale_fn select,
                                    tsv locale, tsv skeleton, tsv ordinal,
                                    tsv value) {
  tsv numeric = tsllvm_rt_unary_plus(value);
  if (numeric == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  char *tag = copy_intl_locale(locale);
  char *digits = copy_intl_locale(skeleton);
  uint16_t category[8];
  int32_t length = tag && digits ? select(tag, digits, (int32_t)to_d(ordinal),
                                          to_d(numeric), category)
                                 : -1;
  free(tag);
  free(digits);
  return intl_plural_category(category, length);
}

tsv tsllvm_rt_intl_plural_range(intl_plural_range_fn select, tsv locale,
                                tsv skeleton, tsv ordinal, tsv start, tsv end) {
  if (start == TSV_UNDEFINED)
    return type_error("Invalid startRange : undefined");
  if (end == TSV_UNDEFINED)
    return type_error("Invalid endRange : undefined");
  tsv first = tsllvm_rt_unary_plus(start);
  if (first == TSV_EXCEPTION)
    return first;
  tsv second = tsllvm_rt_unary_plus(end);
  if (second == TSV_EXCEPTION)
    return second;
  double start_number = to_d(first), end_number = to_d(second);
  if (isnan(start_number))
    return range_error("Invalid startRange : NaN");
  if (isnan(end_number))
    return range_error("Invalid endRange : NaN");
  char *tag = copy_intl_locale(locale);
  char *digits = copy_intl_locale(skeleton);
  uint16_t category[8];
  int32_t length = tag && digits ? select(tag, digits, (int32_t)to_d(ordinal),
                                          start_number, end_number, category)
                                 : -1;
  free(tag);
  free(digits);
  return intl_plural_category(category, length);
}
