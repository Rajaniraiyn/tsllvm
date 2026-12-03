// Included after the common PluralRules runtime configuration.
#include "../icu/tsllvm_icu_plural.h"

typedef int32_t (*intl_plural_categories_fn)(const char *, int32_t);

static struct {
  intl_canonicalizer canonicalize;
  intl_locale_resolver resolve;
  intl_plural_select_at_locale_fn select;
  intl_plural_range_fn range;
  intl_plural_categories_fn categories;
  intl_locale_support supports;
} intl_plural_provider;

static const char plural_locale_slot[] = "Intl.PluralRules.locale";
static const char plural_ordinal_slot[] = "Intl.PluralRules.ordinal";
static const char plural_skeleton_slot[] = "Intl.PluralRules.skeleton";

static void init_intl_plural(void);

static bool require_plural_rules(tsv receiver, const char *method) {
  if (intl_private_slot(receiver, plural_locale_slot))
    return true;
  tsstr *description = intl_value_description(receiver);
  if (description)
    PROPERTY_ERROR(ascii("Method Intl.PluralRules.prototype."), ascii(method),
                   ascii(" called on incompatible receiver "), description);
  return false;
}

static tsv plural_select(tsv self, tsv receiver, const tsv *args,
                         uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  if (!require_plural_rules(receiver, "select"))
    return TSV_EXCEPTION;
  return tsllvm_rt_intl_plural_at_locale(
      intl_plural_provider.select,
      intl_private_value(receiver, plural_locale_slot),
      intl_private_value(receiver, plural_skeleton_slot),
      intl_private_value(receiver, plural_ordinal_slot),
      tsllvm_rt_arg(args, count, 0));
}

static tsv plural_range(tsv self, tsv receiver, const tsv *args, uint64_t count,
                        NATIVE_NEW_TARGET) {
  (void)self;
  if (!require_plural_rules(receiver, "selectRange"))
    return TSV_EXCEPTION;
  return tsllvm_rt_intl_plural_range(
      intl_plural_provider.range,
      intl_private_value(receiver, plural_locale_slot),
      intl_private_value(receiver, plural_skeleton_slot),
      intl_private_value(receiver, plural_ordinal_slot),
      tsllvm_rt_arg(args, count, 0), tsllvm_rt_arg(args, count, 1));
}

static tsv resolved_plural_categories(tsv receiver) {
  char *locale =
      copy_intl_locale(intl_private_value(receiver, plural_locale_slot));
  if (!locale)
    return range_error("ICU error");
  int32_t ordinal =
      (int32_t)to_d(intl_private_value(receiver, plural_ordinal_slot));
  int32_t categories = intl_plural_provider.categories(locale, ordinal);
  free(locale);
  if (categories < 0)
    return range_error("ICU error");
  static const char *const names[TSLLVM_PLURAL_CATEGORY_COUNT] = {
      [TSLLVM_PLURAL_ZERO] = "zero", [TSLLVM_PLURAL_ONE] = "one",
      [TSLLVM_PLURAL_TWO] = "two",   [TSLLVM_PLURAL_FEW] = "few",
      [TSLLVM_PLURAL_MANY] = "many", [TSLLVM_PLURAL_OTHER] = "other"};
  tsv array = tsllvm_rt_array_new();
  for (unsigned i = 0; i < TSLLVM_PLURAL_CATEGORY_COUNT; ++i)
    if ((categories & (1 << i)) &&
        tsllvm_rt_array_append(array, from_str(ascii(names[i]))) ==
            TSV_EXCEPTION)
      return TSV_EXCEPTION;
  return array;
}

static tsv plural_resolved_options(tsv self, tsv receiver, const tsv *args,
                                   uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  if (!require_plural_rules(receiver, "resolvedOptions"))
    return TSV_EXCEPTION;
  tsv categories = resolved_plural_categories(receiver);
  if (categories == TSV_EXCEPTION)
    return categories;
  // An empty slot denotes a component absent from the formatter's options.
  static const struct {
    const char *name, *slot;
  } fields[] = {
#define PLURAL_OPTION(name) {#name, "Intl.PluralRules." #name}
      PLURAL_OPTION(locale),
      PLURAL_OPTION(type),
      PLURAL_OPTION(notation),
      PLURAL_OPTION(compactDisplay),
      PLURAL_OPTION(minimumIntegerDigits),
      PLURAL_OPTION(minimumFractionDigits),
      PLURAL_OPTION(maximumFractionDigits),
      PLURAL_OPTION(minimumSignificantDigits),
      PLURAL_OPTION(maximumSignificantDigits),
      {"pluralCategories", NULL},
      PLURAL_OPTION(roundingIncrement),
      PLURAL_OPTION(roundingMode),
      PLURAL_OPTION(roundingPriority),
      PLURAL_OPTION(trailingZeroDisplay),
#undef PLURAL_OPTION
  };
  tsv result = tsllvm_rt_object_new();
  for (size_t i = 0; i < sizeof fields / sizeof *fields; ++i) {
    tsv value = fields[i].slot ? intl_private_value(receiver, fields[i].slot)
                               : categories;
    if (value != TSV_UNDEFINED)
      define(as_object(result), ascii(fields[i].name), value, DATA_PROPERTY);
  }
  return result;
}

static void save_plural_options(tsv receiver, const intl_plural_settings *data,
                                int32_t type) {
#define SAVE(name, value)                                                      \
  set_intl_private_slot(receiver, "Intl.PluralRules." #name, (value))
#define TEXT(name, value) SAVE(name, from_str(ascii(value)))
#define DIGIT(name, value) SAVE(name, from_d(value))
  TEXT(type, plural_types[type]);
  TEXT(notation, plural_notations[data->notation]);
  if (data->notation == 3)
    TEXT(compactDisplay, plural_compact_displays[data->compact_display]);
  const intl_digit_options *digits = &data->digits;
  DIGIT(minimumIntegerDigits, digits->width);
  if (digits->min_significant) {
    DIGIT(minimumSignificantDigits, digits->min_significant);
    DIGIT(maximumSignificantDigits, digits->max_significant);
  } else {
    DIGIT(minimumFractionDigits, digits->min_fraction);
    DIGIT(maximumFractionDigits, digits->max_fraction);
  }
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

static tsv plural_supported(tsv self, tsv receiver, const tsv *args,
                            uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return tsllvm_rt_intl_supported_locales(
      intl_plural_provider.canonicalize, intl_plural_provider.supports,
      "Intl.PluralRules.supportedLocalesOf", tsllvm_rt_arg(args, count, 0),
      tsllvm_rt_arg(args, count, 1));
}

static tsv plural_call(tsv self, tsv receiver, const tsv *args, uint64_t count,
                       NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)count;
  return type_error("Constructor Intl.PluralRules requires 'new'");
}

static tsv plural_construct(tsv self, tsv receiver, const tsv *args,
                            uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv prototype = LAZY_CONSTRUCTOR_PROTOTYPE(new_target, intl_plural_prototype,
                                             init_intl_plural);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  tsv skeleton, ordinal;
  intl_plural_settings settings;
  tsv locale = configure_intl_plural(
      intl_plural_provider.canonicalize, intl_plural_provider.resolve,
      tsllvm_rt_arg(args, count, 0), tsllvm_rt_arg(args, count, 1), &skeleton,
      &ordinal, &settings);
  if (locale == TSV_EXCEPTION)
    return locale;
  tsv result = object_new(prototype, TSV_HEAP_OBJECT);
  set_intl_private_slot(result, plural_locale_slot, locale);
  set_intl_private_slot(result, plural_skeleton_slot, skeleton);
  set_intl_private_slot(result, plural_ordinal_slot, ordinal);
  save_plural_options(result, &settings, (int32_t)to_d(ordinal));
  return result;
}

static void init_intl_plural(void) {
  if (REALM_STATE(intl_plural_constructor))
    return;
  init_intrinsics();
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  REALM_STATE(intl_plural_prototype) = prototype;
  tsv constructor = builtin_constructor(plural_call, plural_construct,
                                        "PluralRules", 0, prototype);
  REALM_STATE(intl_plural_constructor) = constructor;
  install_builtin_method(constructor, "supportedLocalesOf", plural_supported,
                         1);
  install_builtin_method(prototype, "resolvedOptions", plural_resolved_options,
                         0);
  install_builtin_method(prototype, "select", plural_select, 1);
  install_builtin_method(prototype, "selectRange", plural_range, 2);
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("Intl.PluralRules")), CONFIGURABLE);
}

tsv tsllvm_rt_intl_plural_value(intl_canonicalizer canonicalize,
                                intl_locale_resolver resolve,
                                intl_plural_select_at_locale_fn select,
                                intl_plural_range_fn range,
                                intl_plural_categories_fn categories,
                                intl_locale_support supports) {
  intl_plural_provider.canonicalize = canonicalize;
  intl_plural_provider.resolve = resolve;
  intl_plural_provider.select = select;
  intl_plural_provider.range = range;
  intl_plural_provider.categories = categories;
  intl_plural_provider.supports = supports;
  init_intl_plural();
  return REALM_STATE(intl_plural_constructor);
}
