// Included after the shared Collator option and comparison operations.
typedef int32_t (*intl_collator_describer)(const char *,
                                           tsllvm_icu_collator_info *);

static struct {
  intl_canonicalizer canonicalize;
  intl_collator_resolver resolve;
  intl_compare_at_locale_fn compare;
  intl_collator_describer describe;
  intl_locale_support supports;
} intl_collator_provider;

static void init_intl_collator(void);

static tsprivate *collator_slot(tsv receiver, const char *name) {
  return is_object(receiver)
             ? find_private(as_object(receiver)->private_elements,
                            TSV_UNDEFINED, ascii(name))
             : NULL;
}

static void set_collator_slot(tsv object, const char *name, tsv value) {
  add_private(&as_object(object)->private_elements, TSV_UNDEFINED, ascii(name),
              PRIVATE_FIELD, value);
}

static tsprivate *require_collator(tsv receiver, const char *method) {
  tsprivate *config = collator_slot(receiver, "Intl.Collator.configuration");
  if (!config)
    PROPERTY_ERROR(ascii(method), diagnostic_value(receiver), empty_string());
  return config;
}

static tsv intl_collator_bound_compare(tsv self, tsv receiver, const tsv *args,
                                       uint64_t count, NATIVE_NEW_TARGET) {
  (void)receiver;
  tsv collator = tsllvm_rt_capture_value(self, 0);
  tsprivate *config = collator_slot(collator, "Intl.Collator.configuration");
  return tsllvm_rt_intl_collator_at_locale(
      intl_collator_provider.compare, config->value,
      tsllvm_rt_arg(args, count, 0), tsllvm_rt_arg(args, count, 1));
}

static tsv intl_collator_compare_get(tsv self, tsv receiver, const tsv *args,
                                     uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  if (!require_collator(receiver, "Method get Intl.Collator.prototype.compare "
                                  "called on incompatible receiver "))
    return TSV_EXCEPTION;
  tsprivate *saved = collator_slot(receiver, "Intl.Collator.boundCompare");
  if (saved)
    return saved->value;
  tsv compare = tsllvm_rt_closure(
      intl_collator_bound_compare, from_str(empty_string()),
      from_str(ascii("function () { [native code] }")), 2, 0, 1);
  tsllvm_rt_capture_set_value(compare, 0, receiver);
  set_collator_slot(receiver, "Intl.Collator.boundCompare", compare);
  return compare;
}

static tsv intl_collator_resolved_options(tsv self, tsv receiver,
                                          const tsv *args, uint64_t count,
                                          NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  tsprivate *configuration = require_collator(
      receiver, "Method Intl.Collator.prototype.resolvedOptions called on "
                "incompatible receiver ");
  if (!configuration)
    return TSV_EXCEPTION;
  char *native = copy_intl_locale(configuration->value);
  if (!native)
    return range_error("ICU error");
  tsllvm_icu_collator_info info;
  int32_t ok = intl_collator_provider.describe(native, &info);
  free(native);
  if (!ok)
    return range_error("ICU error");

  static const char *const sensitivities[] = {"variant", "base", "accent",
                                              "case", "variant"};
  static const char *const case_first[] = {"false", "false", "upper", "lower"};
  tsv collation =
      from_str(str_from_ascii(info.collation, strlen(info.collation)));
  free(info.collation);
  tsv result = object_new(object_prototype, TSV_HEAP_OBJECT);
  tsobject *object = as_object(result);
  const unsigned attrs = WRITABLE | ENUMERABLE | CONFIGURABLE;
  define(object, ascii("locale"),
         collator_slot(receiver, "Intl.Collator.locale")->value, attrs);
  define(object, ascii("usage"),
         from_str(ascii(info.search ? "search" : "sort")), attrs);
  define(object, ascii("sensitivity"),
         from_str(ascii(sensitivities[info.options.sensitivity])), attrs);
  define(object, ascii("ignorePunctuation"),
         from_bool(info.options.ignore_punctuation == TSLLVM_ICU_SWITCH_ON),
         attrs);
  define(object, ascii("collation"), collation, attrs);
  define(object, ascii("numeric"),
         from_bool(info.options.numeric == TSLLVM_ICU_SWITCH_ON), attrs);
  define(object, ascii("caseFirst"),
         from_str(ascii(case_first[info.options.case_first])), attrs);
  return result;
}

static tsv intl_collator_supported_locales(tsv self, tsv receiver,
                                           const tsv *args, uint64_t count,
                                           NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return tsllvm_rt_intl_supported_locales(
      intl_collator_provider.canonicalize, intl_collator_provider.supports,
      "Intl.Collator.supportedLocalesOf", tsllvm_rt_arg(args, count, 0),
      tsllvm_rt_arg(args, count, 1));
}

static tsv intl_collator_construct(tsv self, tsv receiver, const tsv *args,
                                   uint64_t count, NATIVE_NEW_TARGET) {
  (void)receiver;
  tsv prototype = LAZY_CONSTRUCTOR_PROTOTYPE(
      new_target == TSV_UNDEFINED ? self : new_target, intl_collator_prototype,
      init_intl_collator);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  tsv locale;
  tsv configuration = configure_intl_collator(
      intl_collator_provider.canonicalize, intl_collator_provider.resolve,
      "Intl.Collator", tsllvm_rt_arg(args, count, 0),
      tsllvm_rt_arg(args, count, 1), &locale);
  if (configuration == TSV_EXCEPTION)
    return configuration;
  tsv object = object_new(prototype, TSV_HEAP_OBJECT);
  set_collator_slot(object, "Intl.Collator.configuration", configuration);
  set_collator_slot(object, "Intl.Collator.locale", locale);
  return object;
}

static void init_intl_collator(void) {
  if (REALM_STATE(intl_collator_constructor))
    return;
  init_intrinsics();
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  REALM_STATE(intl_collator_prototype) = prototype;
  tsv constructor =
      builtin_constructor(intl_collator_construct, intl_collator_construct,
                          "Collator", 0, prototype);
  REALM_STATE(intl_collator_constructor) = constructor;
  define(as_object(constructor), ascii("supportedLocalesOf"),
         native(intl_collator_supported_locales, "supportedLocalesOf", 1),
         WRITABLE | CONFIGURABLE);
  define(as_object(prototype), ascii("resolvedOptions"),
         native(intl_collator_resolved_options, "resolvedOptions", 0),
         WRITABLE | CONFIGURABLE);
  builtin_getter(prototype, ascii("compare"), intl_collator_compare_get,
                 "get compare");
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("Intl.Collator")), CONFIGURABLE);
}

tsv tsllvm_rt_intl_collator_value(intl_canonicalizer canonicalize,
                                  intl_collator_resolver resolve,
                                  intl_compare_at_locale_fn compare,
                                  intl_collator_describer describe,
                                  intl_locale_support supports) {
  intl_collator_provider.canonicalize = canonicalize;
  intl_collator_provider.resolve = resolve;
  intl_collator_provider.compare = compare;
  intl_collator_provider.describe = describe;
  intl_collator_provider.supports = supports;
  init_intl_collator();
  return REALM_STATE(intl_collator_constructor);
}
