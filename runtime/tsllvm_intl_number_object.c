// Included after the shared NumberFormat option and formatting operations.
typedef int32_t (*intl_numbering_system)(const char *, char *);

static struct {
  intl_canonicalizer canonicalize;
  intl_number_locale_config resolve;
  intl_currency_digits currency_size;
  intl_localized_number_format format;
  intl_number_locale_parts_fn parts;
  tsllvm_icu_number_range_fn range;
  intl_numbering_system numbering;
  intl_locale_support supports;
} intl_number_provider;

STATIC_STRING_VALUE(intl_fallback_symbol, TSV_HEAP_SYMBOL,
                    SYMBOL_HAS_DESCRIPTION, "IntlLegacyConstructedSymbol")

static void init_intl_number(void);

static tsv number_private(tsv formatter, const char *key) {
  tsprivate *slot = intl_private_slot(formatter, key);
  return slot ? slot->value : TSV_UNDEFINED;
}

static tsv require_number_format(tsv receiver, const char *method,
                                 bool legacy) {
  if (legacy && is_object(receiver)) {
    tsv instance =
        ordinary_has_instance(receiver, REALM_STATE(intl_number_constructor));
    if (instance == TSV_EXCEPTION)
      return instance;
    if (instance == TSV_TRUE &&
        !intl_private_slot(receiver, "Intl.NumberFormat.skeleton"))
      receiver = get_property(receiver, intl_fallback_symbol());
    if (receiver == TSV_EXCEPTION ||
        intl_private_slot(receiver, "Intl.NumberFormat.skeleton"))
      return receiver;
    return type_error(
        "Method UnwrapNumberFormat called on incompatible receiver undefined");
  }
  if (intl_private_slot(receiver, "Intl.NumberFormat.skeleton"))
    return receiver;
  tsstr *name = intl_value_description(receiver);
  return name ? PROPERTY_ERROR(ascii(method),
                               ascii(" called on incompatible receiver "), name)
              : TSV_EXCEPTION;
}

static tsv number_format_bound(tsv self, tsv receiver, const tsv *args,
                               uint64_t count, NATIVE_NEW_TARGET) {
  (void)receiver;
  tsv formatter = tsllvm_rt_capture_value(self, 0);
  return tsllvm_rt_intl_number_configured(
      intl_number_provider.format,
      number_private(formatter, "Intl.NumberFormat.effectiveLocale"),
      number_private(formatter, "Intl.NumberFormat.skeleton"),
      tsllvm_rt_arg(args, count, 0));
}

static tsv number_format_get(tsv self, tsv receiver, const tsv *args,
                             uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  tsv formatter = require_number_format(
      receiver, "Method get Intl.NumberFormat.prototype.format", true);
  if (formatter == TSV_EXCEPTION)
    return formatter;
  tsv saved = number_private(formatter, "Intl.NumberFormat.boundFormat");
  if (saved != TSV_UNDEFINED)
    return saved;
  tsv format = tsllvm_rt_closure(
      number_format_bound, from_str(empty_string()),
      from_str(ascii("function () { [native code] }")), 1, 0, 1);
  tsllvm_rt_capture_set_value(format, 0, formatter);
  set_intl_private_slot(formatter, "Intl.NumberFormat.boundFormat", format);
  return format;
}

static tsv number_format_parts(tsv self, tsv receiver, const tsv *args,
                               uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  tsv formatter = require_number_format(
      receiver, "Method Intl.NumberFormat.prototype.formatToParts", false);
  if (formatter == TSV_EXCEPTION)
    return formatter;
  return tsllvm_rt_intl_number_parts_configured(
      intl_number_provider.parts,
      number_private(formatter, "Intl.NumberFormat.effectiveLocale"),
      number_private(formatter, "Intl.NumberFormat.skeleton"),
      tsllvm_rt_arg(args, count, 0));
}

static tsv number_format_range_impl(tsv receiver, const tsv *args,
                                    uint64_t count, bool parts) {
  tsv formatter = require_number_format(
      receiver,
      parts ? "Method Intl.NumberFormat.prototype.formatRangeToParts"
            : "Method Intl.NumberFormat.prototype.formatRange",
      false);
  if (formatter == TSV_EXCEPTION)
    return formatter;
  return tsllvm_rt_intl_number_range(
      intl_number_provider.range,
      number_private(formatter, "Intl.NumberFormat.effectiveLocale"),
      number_private(formatter, "Intl.NumberFormat.locale"),
      number_private(formatter, "Intl.NumberFormat.skeleton"),
      tsllvm_rt_arg(args, count, 0), tsllvm_rt_arg(args, count, 1), parts);
}

static tsv number_format_range(tsv self, tsv receiver, const tsv *args,
                               uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  return number_format_range_impl(receiver, args, count, false);
}

static tsv number_format_range_parts(tsv self, tsv receiver, const tsv *args,
                                     uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  return number_format_range_impl(receiver, args, count, true);
}

// The keys are in specification order. Absent service and precision slots
// stay absent when the method creates a fresh options object.
#define NUMBER_OPTION_FIELDS(X)                                                \
  X(locale)                                                                    \
  X(numberingSystem) X(style) X(currency) X(currencyDisplay) X(currencySign)   \
      X(unit) X(unitDisplay) X(minimumIntegerDigits) X(minimumFractionDigits)  \
          X(maximumFractionDigits) X(minimumSignificantDigits)                 \
              X(maximumSignificantDigits) X(useGrouping) X(notation)           \
                  X(compactDisplay) X(signDisplay) X(roundingIncrement)        \
                      X(roundingMode) X(roundingPriority)                      \
                          X(trailingZeroDisplay)

static void save_number_format_options(tsv formatter,
                                       const intl_number_settings *settings) {
#define SAVE(name, value)                                                      \
  set_intl_private_slot(formatter, "Intl.NumberFormat." #name, (value))
#define TEXT(name, value) SAVE(name, from_str(ascii(value)))
#define DIGIT(name, value) SAVE(name, from_d(value))
  TEXT(style, intl_number_styles[settings->style]);
  if (settings->style == INTL_NUMBER_CURRENCY) {
    tsstr *currency = str_alloc(3);
    memcpy(currency->units, settings->currency, 3 * sizeof(uint16_t));
    SAVE(currency, from_str(currency));
    TEXT(currencyDisplay,
         intl_number_currency_displays[settings->currency_display]);
    TEXT(currencySign, intl_number_currency_signs[settings->accounting]);
  }
  if (settings->style == INTL_NUMBER_UNIT) {
    TEXT(unit, settings->unit);
    TEXT(unitDisplay, intl_number_unit_displays[settings->unit_display]);
  }
  const intl_digit_options *digits = &settings->digits;
  DIGIT(minimumIntegerDigits, digits->width);
  if (digits->min_fraction >= 0) {
    DIGIT(minimumFractionDigits, digits->min_fraction);
    DIGIT(maximumFractionDigits, digits->max_fraction);
  }
  if (digits->min_significant) {
    DIGIT(minimumSignificantDigits, digits->min_significant);
    DIGIT(maximumSignificantDigits, digits->max_significant);
  }
  static const char *const grouping_values[] = {NULL, "auto", "min2", "always"};
  if (settings->grouping)
    TEXT(useGrouping, grouping_values[settings->grouping]);
  else
    SAVE(useGrouping, TSV_FALSE);
  TEXT(notation, intl_number_notations[settings->notation]);
  if (settings->notation == 3)
    TEXT(compactDisplay,
         intl_number_compact_displays[settings->compact_display]);
  TEXT(signDisplay, intl_number_sign_displays[settings->sign]);
  DIGIT(roundingIncrement, digits->increment);
  TEXT(roundingMode, intl_rounding_modes[digits->rounding]);
  int priority = digits->priority;
  if (!priority && digits->min_fraction >= 0 && digits->min_significant)
    priority = 1;
  TEXT(roundingPriority, intl_rounding_priorities[priority]);
  TEXT(trailingZeroDisplay,
       digits->strip_integer_zeroes ? "stripIfInteger" : "auto");
#undef DIGIT
#undef TEXT
#undef SAVE
}

static tsv number_format_resolved(tsv self, tsv receiver, const tsv *args,
                                  uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  tsv formatter = require_number_format(
      receiver, "Method Intl.NumberFormat.prototype.resolvedOptions", true);
  if (formatter == TSV_EXCEPTION)
    return formatter;
  tsv system = number_private(formatter, "Intl.NumberFormat.numberingSystem");
  if (system == TSV_UNDEFINED) {
    char *locale = copy_intl_locale(
        number_private(formatter, "Intl.NumberFormat.effectiveLocale"));
    if (!locale)
      return type_error("ICU error");
    char name[9];
    int32_t length = intl_number_provider.numbering(locale, name);
    free(locale);
    if (!length)
      return type_error("ICU error");
    system = from_str(str_from_ascii(name, (size_t)length));
    set_intl_private_slot(formatter, "Intl.NumberFormat.numberingSystem",
                          system);
  }

  static const struct {
    const char *name, *slot;
  } fields[] = {
#define OPTION(name) {#name, "Intl.NumberFormat." #name},
      NUMBER_OPTION_FIELDS(OPTION)
#undef OPTION
  };
  tsv result = tsllvm_rt_object_new();
  for (size_t i = 0; i < sizeof fields / sizeof *fields; ++i) {
    tsv value = number_private(formatter, fields[i].slot);
    if (value != TSV_UNDEFINED)
      define(as_object(result), ascii(fields[i].name), value, DATA_PROPERTY);
  }
  return result;
}
#undef NUMBER_OPTION_FIELDS

static tsv number_format_supported_locales(tsv self, tsv receiver,
                                           const tsv *args, uint64_t count,
                                           NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return tsllvm_rt_intl_supported_locales(
      intl_number_provider.canonicalize, intl_number_provider.supports,
      "Intl.NumberFormat.supportedLocalesOf", tsllvm_rt_arg(args, count, 0),
      tsllvm_rt_arg(args, count, 1));
}

static tsv number_format_construct(tsv self, tsv receiver, const tsv *args,
                                   uint64_t count, NATIVE_NEW_TARGET) {
  bool called = new_target == TSV_UNDEFINED;
  tsv prototype = LAZY_CONSTRUCTOR_PROTOTYPE(
      called ? self : new_target, intl_number_prototype, init_intl_number);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  tsv skeleton, public_locale;
  intl_number_settings options;
  tsv effective = configure_intl_number(
      intl_number_provider.canonicalize, intl_number_provider.resolve,
      intl_number_provider.currency_size, "Intl.NumberFormat",
      tsllvm_rt_arg(args, count, 0), tsllvm_rt_arg(args, count, 1), &skeleton,
      &public_locale, &options);
  if (effective == TSV_EXCEPTION)
    return effective;
  tsv formatter = object_new(prototype, TSV_HEAP_OBJECT);
  set_intl_private_slot(formatter, "Intl.NumberFormat.skeleton", skeleton);
  set_intl_private_slot(formatter, "Intl.NumberFormat.locale", public_locale);
  set_intl_private_slot(formatter, "Intl.NumberFormat.effectiveLocale",
                        effective);
  save_number_format_options(formatter, &options);
  if (called) {
    tsv instance = ordinary_has_instance(receiver, self);
    if (instance == TSV_EXCEPTION)
      return instance;
    if (instance == TSV_TRUE) {
      requested_descriptor fallback = {
          .present = HAS_VALUE | WRITABLE | ENUMERABLE | CONFIGURABLE,
          .value = formatter,
      };
      if (define_own_or_throw(receiver, intl_fallback_symbol(), fallback) ==
          TSV_EXCEPTION)
        return TSV_EXCEPTION;
      return receiver;
    }
  }
  return formatter;
}

static void init_intl_number(void) {
  if (REALM_STATE(intl_number_constructor))
    return;
  init_intrinsics();
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  REALM_STATE(intl_number_prototype) = prototype;
  tsv constructor =
      builtin_constructor(number_format_construct, number_format_construct,
                          "NumberFormat", 0, prototype);
  REALM_STATE(intl_number_constructor) = constructor;
  install_builtin_method(constructor, "supportedLocalesOf",
                         number_format_supported_locales, 1);
  install_builtin_method(prototype, "resolvedOptions", number_format_resolved,
                         0);
  install_builtin_method(prototype, "formatToParts", number_format_parts, 1);
  builtin_getter(prototype, ascii("format"), number_format_get, "get format");
  install_builtin_method(prototype, "formatRange", number_format_range, 2);
  install_builtin_method(prototype, "formatRangeToParts",
                         number_format_range_parts, 2);
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("Intl.NumberFormat")), CONFIGURABLE);
}

tsv tsllvm_rt_intl_number_value(
    intl_canonicalizer canonicalize, intl_number_locale_config resolve,
    intl_currency_digits currency_size, intl_localized_number_format format,
    intl_number_locale_parts_fn parts, tsllvm_icu_number_range_fn range,
    intl_numbering_system numbering, intl_locale_support supports) {
  intl_number_provider.canonicalize = canonicalize;
  intl_number_provider.resolve = resolve;
  intl_number_provider.currency_size = currency_size;
  intl_number_provider.format = format;
  intl_number_provider.parts = parts;
  intl_number_provider.range = range;
  intl_number_provider.numbering = numbering;
  intl_number_provider.supports = supports;
  init_intl_number();
  return REALM_STATE(intl_number_constructor);
}
