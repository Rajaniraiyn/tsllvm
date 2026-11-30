// Included after the shared native DateTimeFormat operations.
#include "tsllvm_icu_date_info.h"

static struct {
  intl_canonicalizer canonicalize;
  intl_date_locale_config resolve;
  intl_date_zone_fn zone;
  intl_date_prepare_fn prime;
  intl_date_configured_format format;
  tsllvm_icu_date_parts_fn parts;
  tsllvm_icu_date_range_fn range;
  tsllvm_icu_date_describe_fn describe;
  intl_locale_support supports;
} intl_date_provider;

static void init_intl_date_formatter(void);

static const char date_brand[] = "Intl.DateTimeFormat.effectiveLocale";

static tsv date_private(tsv formatter, const char *key) {
  tsprivate *slot = intl_private_slot(formatter, key);
  return slot ? slot->value : TSV_UNDEFINED;
}

static tsv require_date_format(tsv receiver, const char *method, bool legacy) {
  tsv formatter = receiver;
  if (legacy && is_object(receiver)) {
    formatter = intl_legacy_receiver(
        receiver, REALM_STATE(intl_date_constructor), date_brand);
    if (formatter == TSV_EXCEPTION)
      return formatter;
    method = "Method UnwrapDateTimeFormat";
  }
  if (intl_private_slot(formatter, date_brand))
    return formatter;
  tsstr *description = intl_value_description(receiver);
  return description
             ? PROPERTY_ERROR(ascii(method),
                              ascii(" called on incompatible receiver "),
                              description)
             : TSV_EXCEPTION;
}

static tsv date_format_bound(tsv self, tsv receiver, const tsv *args,
                             uint64_t count, NATIVE_NEW_TARGET) {
  (void)receiver;
  tsv formatter = tsllvm_rt_capture_value(self, 0);
  return tsllvm_rt_intl_date_configured(
      intl_date_provider.format, date_private(formatter, date_brand),
      date_private(formatter, "Intl.DateTimeFormat.fields"),
      date_private(formatter, "Intl.DateTimeFormat.zone"),
      date_private(formatter, "Intl.DateTimeFormat.flags"),
      tsllvm_rt_arg(args, count, 0));
}

static tsv date_format_get(tsv self, tsv receiver, const tsv *args,
                           uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  tsv formatter = require_date_format(
      receiver, "Method get Intl.DateTimeFormat.prototype.format", true);
  if (formatter == TSV_EXCEPTION)
    return formatter;
  const char *key = "Intl.DateTimeFormat.boundFormat";
  tsv saved = date_private(formatter, key);
  if (saved != TSV_UNDEFINED)
    return saved;
  tsv format = tsllvm_rt_closure(
      date_format_bound, from_str(empty_string()),
      from_str(ascii("function () { [native code] }")), 1, 0, 1);
  tsllvm_rt_capture_set_value(format, 0, formatter);
  set_intl_private_slot(formatter, key, format);
  return format;
}

static tsv date_format_parts_method(tsv self, tsv receiver, const tsv *args,
                                    uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  tsv formatter = require_date_format(
      receiver, "Method Intl.DateTimeFormat.prototype.formatToParts", false);
  if (formatter == TSV_EXCEPTION)
    return formatter;
  return tsllvm_rt_intl_date_parts_configured(
      intl_date_provider.parts, date_private(formatter, date_brand),
      date_private(formatter, "Intl.DateTimeFormat.fields"),
      date_private(formatter, "Intl.DateTimeFormat.zone"),
      date_private(formatter, "Intl.DateTimeFormat.flags"),
      tsllvm_rt_arg(args, count, 0));
}

static tsv date_range_method(tsv receiver, const tsv *args, uint64_t count,
                             bool parts) {
  tsv formatter = require_date_format(
      receiver,
      parts ? "Method Intl.DateTimeFormat.prototype.formatRangeToParts"
            : "Method Intl.DateTimeFormat.prototype.formatRange",
      false);
  if (formatter == TSV_EXCEPTION)
    return formatter;
  return tsllvm_rt_intl_date_range(
      intl_date_provider.range, date_private(formatter, date_brand),
      date_private(formatter, "Intl.DateTimeFormat.fields"),
      date_private(formatter, "Intl.DateTimeFormat.zone"),
      date_private(formatter, "Intl.DateTimeFormat.flags"),
      tsllvm_rt_arg(args, count, 0), tsllvm_rt_arg(args, count, 1), parts);
}

static tsv date_format_range_method(tsv self, tsv receiver, const tsv *args,
                                    uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  return date_range_method(receiver, args, count, false);
}

static tsv date_format_range_parts(tsv self, tsv receiver, const tsv *args,
                                   uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  return date_range_method(receiver, args, count, true);
}

static void define_date_option(void *context, const char *key,
                               tsllvm_icu_date_option_kind kind,
                               const uint16_t *units, int32_t length,
                               int32_t number) {
  tsv value = TSV_UNDEFINED;
  if (kind == TSLLVM_DATE_OPTION_NUMBER) {
    value = from_d(number);
  } else if (kind == TSLLVM_DATE_OPTION_BOOLEAN) {
    value = from_bool(number != 0);
  } else if (kind == TSLLVM_DATE_OPTION_STRING) {
    tsstr *string = str_alloc((uint32_t)length);
    memcpy(string->units, units, (size_t)length * sizeof *units);
    value = from_str(string);
  }
  define(as_object(*(tsv *)context), ascii(key), value, DATA_PROPERTY);
}

static tsv date_format_resolved(tsv self, tsv receiver, const tsv *args,
                                uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  tsv formatter = require_date_format(
      receiver, "Method Intl.DateTimeFormat.prototype.resolvedOptions", true);
  if (formatter == TSV_EXCEPTION)
    return formatter;
  char *locale = copy_intl_locale(date_private(formatter, date_brand));
  char *public_locale =
      copy_intl_locale(date_private(formatter, "Intl.DateTimeFormat.locale"));
  char *fields =
      copy_intl_locale(date_private(formatter, "Intl.DateTimeFormat.fields"));
  int32_t zone_length;
  const uint16_t *zone = date_zone_units(
      date_private(formatter, "Intl.DateTimeFormat.zone"), 0, &zone_length);
  int32_t flags =
      (int32_t)to_d(date_private(formatter, "Intl.DateTimeFormat.flags"));
  bool hour_override =
      date_private(formatter, "Intl.DateTimeFormat.hourOverride") == TSV_TRUE;
  tsv options = tsllvm_rt_object_new();
  bool ok = locale && public_locale && fields &&
            intl_date_provider.describe(locale, public_locale, fields, flags,
                                        zone, zone_length, hour_override,
                                        define_date_option, &options);
  free(locale);
  free(public_locale);
  free(fields);
  return ok ? options : type_error("ICU error");
}

static tsv date_format_supported_locales(tsv self, tsv receiver,
                                         const tsv *args, uint64_t count,
                                         NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return tsllvm_rt_intl_supported_locales(
      intl_date_provider.canonicalize, intl_date_provider.supports,
      "Intl.DateTimeFormat.supportedLocalesOf", tsllvm_rt_arg(args, count, 0),
      tsllvm_rt_arg(args, count, 1));
}

static tsv date_format_construct(tsv self, tsv receiver, const tsv *args,
                                 uint64_t count, NATIVE_NEW_TARGET) {
  bool called = new_target == TSV_UNDEFINED;
  tsv prototype =
      LAZY_CONSTRUCTOR_PROTOTYPE(called ? self : new_target,
                                 intl_date_prototype, init_intl_date_formatter);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  intl_date_configuration configuration;
  tsv locale = configure_intl_date(
      intl_date_provider.canonicalize, intl_date_provider.resolve,
      intl_date_provider.zone, intl_date_provider.prime,
      tsllvm_rt_arg(args, count, 0), tsllvm_rt_arg(args, count, 1),
      "Intl.DateTimeFormat", INTL_DATE_FORMAT, true, &configuration);
  if (locale == TSV_EXCEPTION)
    return locale;
  tsv formatter = object_new(prototype, TSV_HEAP_OBJECT);
  set_intl_private_slot(formatter, date_brand, locale);
  set_intl_private_slot(formatter, "Intl.DateTimeFormat.locale",
                        configuration.public_locale);
  set_intl_private_slot(formatter, "Intl.DateTimeFormat.fields",
                        configuration.fields);
  set_intl_private_slot(formatter, "Intl.DateTimeFormat.zone",
                        configuration.zone);
  set_intl_private_slot(formatter, "Intl.DateTimeFormat.flags",
                        configuration.flags);
  set_intl_private_slot(formatter, "Intl.DateTimeFormat.hourOverride",
                        from_bool(configuration.hour_override));
  return called ? intl_legacy_wrap(receiver, self, formatter) : formatter;
}

static void init_intl_date_formatter(void) {
  if (REALM_STATE(intl_date_constructor))
    return;
  init_intrinsics();
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  REALM_STATE(intl_date_prototype) = prototype;
  tsv constructor =
      builtin_constructor(date_format_construct, date_format_construct,
                          "DateTimeFormat", 0, prototype);
  REALM_STATE(intl_date_constructor) = constructor;
  install_builtin_method(constructor, "supportedLocalesOf",
                         date_format_supported_locales, 1);
  install_builtin_method(prototype, "resolvedOptions", date_format_resolved, 0);
  install_builtin_method(prototype, "formatToParts", date_format_parts_method,
                         1);
  builtin_getter(prototype, ascii("format"), date_format_get, "get format");
  install_builtin_method(prototype, "formatRange", date_format_range_method, 2);
  install_builtin_method(prototype, "formatRangeToParts",
                         date_format_range_parts, 2);
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("Intl.DateTimeFormat")), CONFIGURABLE);
}

tsv tsllvm_rt_intl_date_value(
    intl_canonicalizer canonicalize, intl_date_locale_config resolve,
    intl_date_zone_fn zone, intl_date_prepare_fn prime,
    intl_date_configured_format format, tsllvm_icu_date_parts_fn parts,
    tsllvm_icu_date_range_fn range, tsllvm_icu_date_describe_fn describe,
    intl_locale_support supports) {
  intl_date_provider.canonicalize = canonicalize;
  intl_date_provider.resolve = resolve;
  intl_date_provider.zone = zone;
  intl_date_provider.prime = prime;
  intl_date_provider.format = format;
  intl_date_provider.parts = parts;
  intl_date_provider.range = range;
  intl_date_provider.describe = describe;
  intl_date_provider.supports = supports;
  init_intl_date_formatter();
  return REALM_STATE(intl_date_constructor);
}
