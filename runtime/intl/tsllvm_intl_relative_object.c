// Included after the shared RelativeTimeFormat operations.
typedef char *(*intl_relative_numbering)(const char *);

static struct {
  intl_canonicalizer canonicalize;
  intl_relative_locale_resolver resolve;
  intl_relative_locale_format_fn format;
  intl_relative_locale_parts_fn parts;
  intl_relative_numbering numbering;
  intl_locale_support supports;
} intl_relative_provider;

static void init_intl_relative(void);

static tsprivate *require_relative_time(tsv receiver, const char *method) {
  tsprivate *configuration =
      intl_private_slot(receiver, "Intl.RelativeTimeFormat.configuration");
  if (!configuration) {
    tsstr *value = intl_value_description(receiver);
    if (value)
      PROPERTY_ERROR(ascii("Method Intl.RelativeTimeFormat.prototype."),
                     ascii(method), ascii(" called on incompatible receiver "),
                     value);
  }
  return configuration;
}

static tsv relative_object_format(tsv self, tsv receiver, const tsv *args,
                                  uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  tsprivate *configuration = require_relative_time(receiver, "format");
  if (!configuration)
    return TSV_EXCEPTION;
  tsv flags =
      intl_private_slot(receiver, "Intl.RelativeTimeFormat.options")->value;
  return tsllvm_rt_intl_relative_at_locale(
      intl_relative_provider.format, configuration->value, flags,
      tsllvm_rt_arg(args, count, 0), tsllvm_rt_arg(args, count, 1));
}

static tsv relative_object_parts(tsv self, tsv receiver, const tsv *args,
                                 uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  tsprivate *configuration = require_relative_time(receiver, "formatToParts");
  if (!configuration)
    return TSV_EXCEPTION;
  tsv flags =
      intl_private_slot(receiver, "Intl.RelativeTimeFormat.options")->value;
  return tsllvm_rt_intl_relative_parts_at_locale(
      intl_relative_provider.parts, configuration->value, flags,
      tsllvm_rt_arg(args, count, 0), tsllvm_rt_arg(args, count, 1));
}

static tsv relative_object_options(tsv self, tsv receiver, const tsv *args,
                                   uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  tsprivate *configuration = require_relative_time(receiver, "resolvedOptions");
  if (!configuration)
    return TSV_EXCEPTION;
  char *locale = copy_intl_locale(configuration->value);
  if (!locale)
    return range_error("ICU error");
  char *system = intl_relative_provider.numbering(locale);
  free(locale);
  if (!system)
    return range_error("ICU error");
  tsv numbering = from_str(str_from_ascii(system, strlen(system)));
  free(system);
  int32_t flags = (int32_t)to_d(
      intl_private_slot(receiver, "Intl.RelativeTimeFormat.options")->value);
  tsv result = tsllvm_rt_object_new();
  define(as_object(result), ascii("locale"),
         intl_private_slot(receiver, "Intl.RelativeTimeFormat.locale")->value,
         DATA_PROPERTY);
  define(as_object(result), ascii("style"),
         from_str(ascii(relative_styles[flags & 3])), DATA_PROPERTY);
  define(as_object(result), ascii("numeric"),
         from_str(ascii(relative_numerics[(flags >> 2) & 1])), DATA_PROPERTY);
  define(as_object(result), ascii("numberingSystem"), numbering, DATA_PROPERTY);
  return result;
}

static tsv relative_object_supported_locales(tsv self, tsv receiver,
                                             const tsv *args, uint64_t count,
                                             NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return tsllvm_rt_intl_supported_locales(
      intl_relative_provider.canonicalize, intl_relative_provider.supports,
      "Intl.RelativeTimeFormat.supportedLocalesOf",
      tsllvm_rt_arg(args, count, 0), tsllvm_rt_arg(args, count, 1));
}

static tsv relative_object_call(tsv self, tsv receiver, const tsv *args,
                                uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)count;
  return type_error("Constructor Intl.RelativeTimeFormat requires 'new'");
}

static tsv relative_object_construct(tsv self, tsv receiver, const tsv *args,
                                     uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv prototype = LAZY_CONSTRUCTOR_PROTOTYPE(
      new_target, intl_relative_prototype, init_intl_relative);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  tsv flags, locale;
  tsv configuration = configure_relative_time(
      intl_relative_provider.canonicalize, intl_relative_provider.resolve,
      tsllvm_rt_arg(args, count, 0), tsllvm_rt_arg(args, count, 1), &flags,
      &locale);
  if (configuration == TSV_EXCEPTION)
    return configuration;
  tsv object = object_new(prototype, TSV_HEAP_OBJECT);
  set_intl_private_slot(object, "Intl.RelativeTimeFormat.configuration",
                        configuration);
  set_intl_private_slot(object, "Intl.RelativeTimeFormat.locale", locale);
  set_intl_private_slot(object, "Intl.RelativeTimeFormat.options", flags);
  return object;
}

static void init_intl_relative(void) {
  if (REALM_STATE(intl_relative_constructor))
    return;
  init_intrinsics();
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  REALM_STATE(intl_relative_prototype) = prototype;
  tsv constructor =
      builtin_constructor(relative_object_call, relative_object_construct,
                          "RelativeTimeFormat", 0, prototype);
  REALM_STATE(intl_relative_constructor) = constructor;
  install_builtin_method(constructor, "supportedLocalesOf",
                         relative_object_supported_locales, 1);
  install_builtin_method(prototype, "resolvedOptions", relative_object_options,
                         0);
  install_builtin_method(prototype, "format", relative_object_format, 2);
  install_builtin_method(prototype, "formatToParts", relative_object_parts, 2);
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("Intl.RelativeTimeFormat")), CONFIGURABLE);
}

tsv tsllvm_rt_intl_relative_value(intl_canonicalizer canonicalize,
                                  intl_relative_locale_resolver resolve,
                                  intl_relative_locale_format_fn format,
                                  intl_relative_locale_parts_fn parts,
                                  intl_relative_numbering numbering,
                                  intl_locale_support supports) {
  intl_relative_provider.canonicalize = canonicalize;
  intl_relative_provider.resolve = resolve;
  intl_relative_provider.format = format;
  intl_relative_provider.parts = parts;
  intl_relative_provider.numbering = numbering;
  intl_relative_provider.supports = supports;
  init_intl_relative();
  return REALM_STATE(intl_relative_constructor);
}
