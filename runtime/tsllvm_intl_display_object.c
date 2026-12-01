// Included after the shared DisplayNames operations.
typedef char *(*intl_display_describe_fn)(const char *, int32_t);

static struct {
  intl_canonicalizer canonicalize;
  intl_locale_resolver resolve;
  intl_display_lookup_locale_fn lookup;
  intl_locale_support supports;
  intl_display_describe_fn describe;
} intl_display_provider;

static const char display_locale_slot[] = "Intl.DisplayNames.locale";
static const char display_options_slot[] = "Intl.DisplayNames.options";
static const char display_public_locale_slot[] =
    "Intl.DisplayNames.publicLocale";

static void init_intl_display(void);

static bool require_display_names(tsv receiver, const char *method) {
  if (intl_private_slot(receiver, display_locale_slot))
    return true;
  tsstr *description = intl_value_description(receiver);
  if (description)
    PROPERTY_ERROR(ascii("Method Intl.DisplayNames.prototype."), ascii(method),
                   ascii(" called on incompatible receiver "), description);
  return false;
}

static tsv display_name_of(tsv self, tsv receiver, const tsv *args,
                           uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  if (!require_display_names(receiver, "of"))
    return TSV_EXCEPTION;
  return tsllvm_rt_intl_display_name(
      intl_display_provider.lookup,
      intl_private_value(receiver, display_locale_slot),
      intl_private_value(receiver, display_options_slot),
      tsllvm_rt_arg(args, count, 0));
}

static tsv display_resolved(tsv self, tsv receiver, const tsv *args,
                            uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  if (!require_display_names(receiver, "resolvedOptions"))
    return TSV_EXCEPTION;
  tsv result = object_new(object_prototype, TSV_HEAP_OBJECT);
  tsobject *object = as_object(result);
  int32_t options =
      (int32_t)to_d(intl_private_value(receiver, display_options_slot));
  int32_t type = options & TSLLVM_DISPLAY_TYPE_MASK;
  int32_t style =
      (options >> TSLLVM_DISPLAY_STYLE_SHIFT) & TSLLVM_DISPLAY_STYLE_MASK;
  define(object, ascii("locale"),
         intl_private_value(receiver, display_public_locale_slot),
         DATA_PROPERTY);
  define(object, ascii("style"), from_str(ascii(display_styles[style])),
         DATA_PROPERTY);
  define(object, ascii("type"),
         from_str(ascii(display_types[type - TSLLVM_DISPLAY_LANGUAGE])),
         DATA_PROPERTY);
  define(object, ascii("fallback"),
         from_str(ascii(
             display_fallbacks[!!(options & TSLLVM_DISPLAY_NO_FALLBACK)])),
         DATA_PROPERTY);
  if (type == TSLLVM_DISPLAY_LANGUAGE)
    define(object, ascii("languageDisplay"),
           from_str(ascii(
               display_language_styles[!!(options & TSLLVM_DISPLAY_STANDARD)])),
           DATA_PROPERTY);
  return result;
}

static tsv display_supported(tsv self, tsv receiver, const tsv *args,
                             uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return tsllvm_rt_intl_supported_locales(
      intl_display_provider.canonicalize, intl_display_provider.supports,
      "Intl.DisplayNames.supportedLocalesOf", tsllvm_rt_arg(args, count, 0),
      tsllvm_rt_arg(args, count, 1));
}

static tsv display_call(tsv self, tsv receiver, const tsv *args, uint64_t count,
                        NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)count;
  return type_error("Constructor Intl.DisplayNames requires 'new'");
}

static tsv display_construct(tsv self, tsv receiver, const tsv *args,
                             uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv prototype = LAZY_CONSTRUCTOR_PROTOTYPE(new_target, intl_display_prototype,
                                             init_intl_display);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  tsv options;
  tsv locale = tsllvm_rt_intl_display_configure(
      intl_display_provider.canonicalize, intl_display_provider.resolve,
      tsllvm_rt_arg(args, count, 0), tsllvm_rt_arg(args, count, 1), &options);
  if (locale == TSV_EXCEPTION)
    return locale;
  char *tag = copy_intl_locale(locale);
  if (!tag)
    return type_error("ICU error");
  char *public_tag =
      intl_display_provider.describe(tag, (int32_t)to_d(options));
  free(tag);
  if (!public_tag)
    return type_error("ICU error");
  tsv public_locale = from_str(str_from_ascii(public_tag, strlen(public_tag)));
  free(public_tag);
  tsv result = object_new(prototype, TSV_HEAP_OBJECT);
  set_intl_private_slot(result, display_locale_slot, locale);
  set_intl_private_slot(result, display_options_slot, options);
  set_intl_private_slot(result, display_public_locale_slot, public_locale);
  return result;
}

static void init_intl_display(void) {
  if (REALM_STATE(intl_display_constructor))
    return;
  init_intrinsics();
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  REALM_STATE(intl_display_prototype) = prototype;
  tsv constructor = builtin_constructor(display_call, display_construct,
                                        "DisplayNames", 2, prototype);
  REALM_STATE(intl_display_constructor) = constructor;
  install_builtin_method(constructor, "supportedLocalesOf", display_supported,
                         1);
  install_builtin_method(prototype, "resolvedOptions", display_resolved, 0);
  install_builtin_method(prototype, "of", display_name_of, 1);
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("Intl.DisplayNames")), CONFIGURABLE);
}

tsv tsllvm_rt_intl_display_value(intl_canonicalizer canonicalize,
                                 intl_locale_resolver resolve,
                                 intl_display_lookup_locale_fn lookup,
                                 intl_locale_support supports,
                                 intl_display_describe_fn describe) {
  intl_display_provider.canonicalize = canonicalize;
  intl_display_provider.resolve = resolve;
  intl_display_provider.lookup = lookup;
  intl_display_provider.supports = supports;
  intl_display_provider.describe = describe;
  init_intl_display();
  return REALM_STATE(intl_display_constructor);
}
