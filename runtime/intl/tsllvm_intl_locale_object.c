// Included after the shared Locale configuration and queries.
#include "../icu/tsllvm_icu_locale_info.h"

typedef int32_t (*intl_locale_values_fn)(const uint16_t *, uint32_t, int32_t,
                                         char ***);

static struct {
  intl_canonicalizer canonicalize;
  intl_locale_builder_open open;
  intl_locale_builder_set set;
  intl_locale_builder_finish finish;
  intl_locale_builder_close close;
  intl_locale_getter inspect;
  intl_locale_transform transform;
  intl_locale_text_direction direction;
  intl_locale_week week;
  intl_locale_values_fn values;
} intl_locale_provider;

static void init_intl_locale(void);

static tsv require_locale_tag(tsv receiver, const char *method) {
  tsv tag = intl_private_value(receiver, locale_tag_slot);
  if (tag != TSV_UNDEFINED)
    return tag;
  tsstr *description = intl_value_description(receiver);
  if (description)
    PROPERTY_ERROR(ascii("Method Intl.Locale.prototype."), ascii(method),
                   ascii(" called on incompatible receiver "), description);
  return TSV_EXCEPTION;
}

static tsv new_locale_value(tsv prototype, tsv tag) {
  tsv result = object_new(prototype, TSV_HEAP_OBJECT);
  set_intl_private_slot(result, locale_tag_slot, tag);
  return result;
}

static tsv locale_call(tsv self, tsv receiver, const tsv *args, uint64_t count,
                       NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)count;
  return type_error("Constructor Intl.Locale requires 'new'");
}

static tsv locale_construct(tsv self, tsv receiver, const tsv *args,
                            uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv prototype = LAZY_CONSTRUCTOR_PROTOTYPE(new_target, intl_locale_prototype,
                                             init_intl_locale);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  tsv tag = tsllvm_rt_intl_locale_configure(
      intl_locale_provider.canonicalize, intl_locale_provider.open,
      intl_locale_provider.set, intl_locale_provider.finish,
      intl_locale_provider.close, tsllvm_rt_arg(args, count, 0),
      tsllvm_rt_arg(args, count, 1));
  return tag == TSV_EXCEPTION ? tag : new_locale_value(prototype, tag);
}

static tsv locale_to_string(tsv self, tsv receiver, const tsv *args,
                            uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  return require_locale_tag(receiver, "toString");
}

static tsv locale_transformed(tsv receiver, bool maximize) {
  tsv tag = require_locale_tag(receiver, maximize ? "maximize" : "minimize");
  if (tag == TSV_EXCEPTION)
    return tag;
  tsv transformed = tsllvm_rt_intl_locale_transform(
      intl_locale_provider.transform, tag, maximize);
  return transformed == TSV_EXCEPTION
             ? transformed
             : new_locale_value(REALM_STATE(intl_locale_prototype),
                                transformed);
}

static tsv locale_maximize(tsv self, tsv receiver, const tsv *args,
                           uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  return locale_transformed(receiver, true);
}

static tsv locale_minimize(tsv self, tsv receiver, const tsv *args,
                           uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  return locale_transformed(receiver, false);
}

static tsv locale_text(tsv self, tsv receiver, const tsv *args, uint64_t count,
                       NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  tsv tag = require_locale_tag(receiver, "getTextInfo");
  return tag == TSV_EXCEPTION ? tag
                              : tsllvm_rt_intl_locale_text_info(
                                    intl_locale_provider.direction, tag);
}

static tsv locale_week(tsv self, tsv receiver, const tsv *args, uint64_t count,
                       NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  tsv tag = require_locale_tag(receiver, "getWeekInfo");
  return tag == TSV_EXCEPTION
             ? tag
             : tsllvm_rt_intl_locale_week_info(intl_locale_provider.week, tag);
}

tsv tsllvm_rt_intl_locale_values(intl_locale_values_fn inspect, tsv locale,
                                 int32_t query) {
  tsstr *tag = as_str(locale);
  char **values;
  int32_t count = inspect(tag->units, tag->len, query, &values);
  if (count == TSLLVM_LOCALE_VALUES_UNDEFINED)
    return TSV_UNDEFINED;
  if (count < 0)
    return range_error("ICU error");
  tsv result = tsllvm_rt_array_new();
  tsv status = result;
  for (int32_t i = 0; i < count; ++i) {
    if (status != TSV_EXCEPTION)
      status = tsllvm_rt_array_append(result, from_str(ascii(values[i])));
    free(values[i]);
  }
  free(values);
  return status == TSV_EXCEPTION ? status : result;
}

#define LOCALE_GETTERS(V)                                                      \
  V(language, TSLLVM_LOCALE_LANGUAGE)                                          \
  V(script, TSLLVM_LOCALE_SCRIPT)                                              \
  V(region, TSLLVM_LOCALE_REGION)                                              \
  V(baseName, TSLLVM_LOCALE_BASE_NAME)                                         \
  V(calendar, TSLLVM_LOCALE_CALENDAR)                                          \
  V(caseFirst, TSLLVM_LOCALE_CASE_FIRST)                                       \
  V(collation, TSLLVM_LOCALE_COLLATION)                                        \
  V(firstDayOfWeek, TSLLVM_LOCALE_FIRST_DAY)                                   \
  V(hourCycle, TSLLVM_LOCALE_HOUR_CYCLE)                                       \
  V(numeric, TSLLVM_LOCALE_NUMERIC)                                            \
  V(numberingSystem, TSLLVM_LOCALE_NUMBERING_SYSTEM)

#define LOCALE_VALUES_METHODS(V)                                               \
  V(getCalendars, TSLLVM_LOCALE_CALENDARS)                                     \
  V(getCollations, TSLLVM_LOCALE_COLLATIONS)                                   \
  V(getHourCycles, TSLLVM_LOCALE_HOUR_CYCLES)                                  \
  V(getNumberingSystems, TSLLVM_LOCALE_NUMBERING_SYSTEMS)                      \
  V(getTimeZones, TSLLVM_LOCALE_TIME_ZONES)

#define LOCALE_GETTER(name, property)                                          \
  static tsv locale_##name(tsv self, tsv receiver, const tsv *args,            \
                           uint64_t count, NATIVE_NEW_TARGET) {                \
    (void)self;                                                                \
    (void)args;                                                                \
    (void)count;                                                               \
    tsv tag = require_locale_tag(receiver, #name);                             \
    return tag == TSV_EXCEPTION                                                \
               ? tag                                                           \
               : tsllvm_rt_intl_locale_property(intl_locale_provider.inspect,  \
                                                tag, property);                \
  }
LOCALE_GETTERS(LOCALE_GETTER)
#undef LOCALE_GETTER

#define LOCALE_VALUES_METHOD(name, query)                                      \
  static tsv locale_##name(tsv self, tsv receiver, const tsv *args,            \
                           uint64_t count, NATIVE_NEW_TARGET) {                \
    (void)self;                                                                \
    (void)args;                                                                \
    (void)count;                                                               \
    tsv tag = require_locale_tag(receiver, #name);                             \
    return tag == TSV_EXCEPTION                                                \
               ? tag                                                           \
               : tsllvm_rt_intl_locale_values(intl_locale_provider.values,     \
                                              tag, query);                     \
  }
LOCALE_VALUES_METHODS(LOCALE_VALUES_METHOD)
#undef LOCALE_VALUES_METHOD

static void init_intl_locale(void) {
  if (REALM_STATE(intl_locale_constructor))
    return;
  init_intrinsics();
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  REALM_STATE(intl_locale_prototype) = prototype;
  REALM_STATE(intl_locale_constructor) = builtin_constructor(
      locale_call, locale_construct, "Locale", 1, prototype);
  install_builtin_method(prototype, "toString", locale_to_string, 0);
  install_builtin_method(prototype, "maximize", locale_maximize, 0);
  install_builtin_method(prototype, "minimize", locale_minimize, 0);
#define INSTALL_GETTER(name, property)                                         \
  builtin_getter(prototype, ascii(#name), locale_##name, "get " #name);
  LOCALE_GETTERS(INSTALL_GETTER)
#undef INSTALL_GETTER
#define INSTALL_VALUES_METHOD(name, query)                                     \
  install_builtin_method(prototype, #name, locale_##name, 0);
  LOCALE_VALUES_METHODS(INSTALL_VALUES_METHOD)
#undef INSTALL_VALUES_METHOD
  install_builtin_method(prototype, "getTextInfo", locale_text, 0);
  install_builtin_method(prototype, "getWeekInfo", locale_week, 0);
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("Intl.Locale")), CONFIGURABLE);
}

#undef LOCALE_GETTERS
#undef LOCALE_VALUES_METHODS

tsv tsllvm_rt_intl_locale_value(
    intl_canonicalizer canonicalize, intl_locale_builder_open open,
    intl_locale_builder_set set, intl_locale_builder_finish finish,
    intl_locale_builder_close close, intl_locale_getter property,
    intl_locale_transform transform, intl_locale_text_direction direction,
    intl_locale_week week, intl_locale_values_fn values) {
  intl_locale_provider.canonicalize = canonicalize;
  intl_locale_provider.open = open;
  intl_locale_provider.set = set;
  intl_locale_provider.finish = finish;
  intl_locale_provider.close = close;
  intl_locale_provider.inspect = property;
  intl_locale_provider.transform = transform;
  intl_locale_provider.direction = direction;
  intl_locale_provider.week = week;
  intl_locale_provider.values = values;
  init_intl_locale();
  return REALM_STATE(intl_locale_constructor);
}
