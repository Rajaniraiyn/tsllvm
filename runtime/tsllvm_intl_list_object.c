// Included after the shared ListFormat locale, option, and iteration
// operations.
static struct {
  intl_canonicalizer canonicalize;
  intl_locale_resolver resolve;
  intl_list_format_at_locale_fn format;
  intl_list_parts_at_locale_fn parts;
  intl_locale_support supports;
} intl_list_provider;

static void init_intl_list(void);

static tsprivate *require_list_format(tsv receiver, const char *method) {
  tsprivate *locale = intl_private_slot(receiver, "Intl.ListFormat.locale");
  if (!locale) {
    tsstr *description = list_value_description(receiver);
    if (description)
      PROPERTY_ERROR(ascii(method), description, empty_string());
  }
  return locale;
}

static tsv intl_list_resolved_options(tsv self, tsv receiver, const tsv *args,
                                      uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  tsprivate *locale = require_list_format(
      receiver, "Method Intl.ListFormat.prototype.resolvedOptions called on "
                "incompatible receiver ");
  if (!locale)
    return TSV_EXCEPTION;
  int32_t flags = (int32_t)to_d(
      intl_private_slot(receiver, "Intl.ListFormat.options")->value);
  tsv result = object_new(object_prototype, TSV_HEAP_OBJECT);
  const unsigned attrs = WRITABLE | ENUMERABLE | CONFIGURABLE;
  define(as_object(result), ascii("locale"), locale->value, attrs);
  define(as_object(result), ascii("type"),
         from_str(ascii(intl_list_types[flags & 3])), attrs);
  define(as_object(result), ascii("style"),
         from_str(ascii(intl_list_styles[(flags >> 2) & 3])), attrs);
  return result;
}

static tsv intl_list_format_value(tsv self, tsv receiver, const tsv *args,
                                  uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  tsprivate *locale =
      require_list_format(receiver, "Method Intl.ListFormat.prototype.format "
                                    "called on incompatible receiver ");
  if (!locale)
    return TSV_EXCEPTION;
  tsv flags = intl_private_slot(receiver, "Intl.ListFormat.options")->value;
  return tsllvm_rt_intl_list_at_locale(intl_list_provider.format, locale->value,
                                       flags, tsllvm_rt_arg(args, count, 0));
}

static tsv intl_list_parts_value(tsv self, tsv receiver, const tsv *args,
                                 uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  tsprivate *locale = require_list_format(
      receiver, "Method Intl.ListFormat.prototype.formatToParts called on "
                "incompatible receiver ");
  if (!locale)
    return TSV_EXCEPTION;
  tsv flags = intl_private_slot(receiver, "Intl.ListFormat.options")->value;
  return tsllvm_rt_intl_list_parts_at_locale(intl_list_provider.parts,
                                             locale->value, flags,
                                             tsllvm_rt_arg(args, count, 0));
}

static tsv intl_list_supported_locales(tsv self, tsv receiver, const tsv *args,
                                       uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return tsllvm_rt_intl_supported_locales(
      intl_list_provider.canonicalize, intl_list_provider.supports,
      "Intl.ListFormat.supportedLocalesOf", tsllvm_rt_arg(args, count, 0),
      tsllvm_rt_arg(args, count, 1));
}

static tsv intl_list_call(tsv self, tsv receiver, const tsv *args,
                          uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)count;
  return type_error("Constructor Intl.ListFormat requires 'new'");
}

static tsv intl_list_construct(tsv self, tsv receiver, const tsv *args,
                               uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv prototype = LAZY_CONSTRUCTOR_PROTOTYPE(new_target, intl_list_prototype,
                                             init_intl_list);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  tsv options = tsllvm_rt_arg(args, count, 1);
  tsv locale = tsllvm_rt_intl_list_resolve_locale(
      intl_list_provider.canonicalize, intl_list_provider.resolve,
      tsllvm_rt_arg(args, count, 0), options);
  if (locale == TSV_EXCEPTION)
    return locale;
  tsv flags = tsllvm_rt_intl_list_style(options);
  if (flags == TSV_EXCEPTION)
    return flags;
  tsv object = object_new(prototype, TSV_HEAP_OBJECT);
  set_intl_private_slot(object, "Intl.ListFormat.locale", locale);
  set_intl_private_slot(object, "Intl.ListFormat.options", flags);
  return object;
}

static void init_intl_list(void) {
  if (REALM_STATE(intl_list_constructor))
    return;
  init_intrinsics();
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  REALM_STATE(intl_list_prototype) = prototype;
  tsv constructor = builtin_constructor(intl_list_call, intl_list_construct,
                                        "ListFormat", 0, prototype);
  REALM_STATE(intl_list_constructor) = constructor;
  install_builtin_method(constructor, "supportedLocalesOf",
                         intl_list_supported_locales, 1);
  install_builtin_method(prototype, "resolvedOptions",
                         intl_list_resolved_options, 0);
  install_builtin_method(prototype, "format", intl_list_format_value, 1);
  install_builtin_method(prototype, "formatToParts", intl_list_parts_value, 1);
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("Intl.ListFormat")), CONFIGURABLE);
}

tsv tsllvm_rt_intl_list_value(intl_canonicalizer canonicalize,
                              intl_locale_resolver resolve,
                              intl_list_format_at_locale_fn format,
                              intl_list_parts_at_locale_fn parts,
                              intl_locale_support supports) {
  intl_list_provider.canonicalize = canonicalize;
  intl_list_provider.resolve = resolve;
  intl_list_provider.format = format;
  intl_list_provider.parts = parts;
  intl_list_provider.supports = supports;
  init_intl_list();
  return REALM_STATE(intl_list_constructor);
}
