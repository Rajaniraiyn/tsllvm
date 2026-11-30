// Included by tsllvm_rt.c after the ordinary object runtime.
static tsprivate *intl_private_slot(tsv receiver, const char *name) {
  return is_object(receiver)
             ? find_private(as_object(receiver)->private_elements,
                            TSV_UNDEFINED, ascii(name))
             : NULL;
}

static void set_intl_private_slot(tsv object, const char *name, tsv value) {
  add_private(&as_object(object)->private_elements, TSV_UNDEFINED, ascii(name),
              PRIVATE_FIELD, value);
}

static tsv intl_private_value(tsv object, const char *name) {
  tsprivate *slot = intl_private_slot(object, name);
  return slot ? slot->value : TSV_UNDEFINED;
}

STATIC_STRING_VALUE(intl_fallback_symbol, TSV_HEAP_SYMBOL,
                    SYMBOL_HAS_DESCRIPTION, "IntlLegacyConstructedSymbol")

static tsv intl_legacy_receiver(tsv receiver, tsv constructor,
                                const char *brand) {
  tsv instance = ordinary_has_instance(receiver, constructor);
  if (instance == TSV_EXCEPTION)
    return instance;
  if (instance == TSV_TRUE && !intl_private_slot(receiver, brand))
    return get_property(receiver, intl_fallback_symbol());
  return receiver;
}

static tsv intl_legacy_wrap(tsv receiver, tsv constructor, tsv formatter) {
  tsv instance = ordinary_has_instance(receiver, constructor);
  if (instance == TSV_EXCEPTION)
    return instance;
  if (instance != TSV_TRUE)
    return formatter;
  requested_descriptor fallback = {
      .present = HAS_VALUE | WRITABLE | ENUMERABLE | CONFIGURABLE,
      .value = formatter,
  };
  return define_own_or_throw(receiver, intl_fallback_symbol(), fallback) ==
                 TSV_EXCEPTION
             ? TSV_EXCEPTION
             : receiver;
}

tsv tsllvm_rt_intl_to_string(tsv value) {
  tsstr *text = to_string(value);
  return text ? from_str(text) : TSV_EXCEPTION;
}

static char *copy_intl_locale(tsv locale) {
  tsstr *tag = as_str(locale);
  char *text = malloc((size_t)tag->len + 1);
  if (!text)
    return NULL;
  for (uint32_t i = 0; i < tag->len; ++i)
    text[i] = (char)tag->units[i];
  text[tag->len] = 0;
  return text;
}

static tsv intl_coerce_options(tsv options, const char *method) {
  if (options == TSV_UNDEFINED)
    return options;
  if (options == TSV_NULL) {
    tsstr *message =
        str_concat(ascii(method), ascii(" called on null or undefined"));
    if (message)
      throw_boxed_error(TYPE_ERROR, from_str(message));
    return TSV_EXCEPTION;
  }
  return to_object(options);
}

static bool intl_unicode_type(const tsstr *text) {
  uint32_t length = 0;
  for (uint32_t i = 0; i < text->len; ++i) {
    uint16_t unit = text->units[i];
    if (unit == '-') {
      if (length < 3)
        return false;
      length = 0;
      continue;
    }
    uint16_t letter = unit | 0x20;
    if (!((letter >= 'a' && letter <= 'z') || (unit >= '0' && unit <= '9')) ||
        ++length > 8)
      return false;
  }
  return length >= 3;
}

static void intl_invalid_option(const char *service, const char *property,
                                tsstr *text) {
  tsstr *message = str_concat(ascii("Value "), text);
  if (message)
    message = str_concat(message, ascii(" out of range for "));
  if (message)
    message = str_concat(message, ascii(service));
  if (message)
    message = str_concat(message, ascii(" options property "));
  if (message)
    message = str_concat(message, ascii(property));
  if (message)
    throw_boxed_error(RANGE_ERROR, from_str(message));
}

static tsv intl_get_option(tsv object, const char *key) {
  return object == TSV_UNDEFINED ? TSV_UNDEFINED
                                 : get_property(object, ascii(key));
}

static int32_t intl_string_option(tsv object, const char *service,
                                  const char *property,
                                  const char *const *choices, size_t count,
                                  int32_t default_value) {
  tsv value = intl_get_option(object, property);
  if (value == TSV_EXCEPTION)
    return -1;
  if (value == TSV_UNDEFINED)
    return default_value;
  tsstr *text = to_string(value);
  if (!text)
    return -1;
  for (size_t i = 0; i < count; ++i)
    if (choices[i] && str_eq(text, ascii(choices[i])))
      return (int32_t)i;
  intl_invalid_option(service, property, text);
  return -1;
}

static bool intl_validate_locale_matcher(tsv options, const char *service) {
  static const char *const matchers[] = {"lookup", "best fit"};
  return intl_string_option(options, service, "localeMatcher", matchers, 2,
                            1) >= 0;
}

static tsv intl_read_numbering_system(tsv options) {
  tsv value = get_property(options, ascii("numberingSystem"));
  if (value == TSV_EXCEPTION || value == TSV_UNDEFINED)
    return value;
  tsstr *text = to_string(value);
  if (!text)
    return TSV_EXCEPTION;
  if (!intl_unicode_type(text)) {
    tsstr *message = str_concat(ascii("Invalid numberingSystem : "), text);
    return message ? throw_boxed_error(RANGE_ERROR, from_str(message))
                   : TSV_EXCEPTION;
  }
  return from_str(text);
}

static bool intl_append_part_with(tsv array, const char *type, tsv value,
                                  const char *key, tsv extra) {
  tsv part = tsllvm_rt_object_new();
  define(as_object(part), ascii("type"), from_str(ascii(type)), DATA_PROPERTY);
  define(as_object(part), ascii("value"), value, DATA_PROPERTY);
  if (extra != TSV_UNDEFINED)
    define(as_object(part), ascii(key), extra, DATA_PROPERTY);
  return tsllvm_rt_array_append(array, part) != TSV_EXCEPTION;
}

static bool intl_append_part(tsv array, const char *type, tsv value, tsv unit) {
  return intl_append_part_with(array, type, value, "unit", unit);
}

static int32_t intl_append_utf16_part(void *result, const char *type,
                                      const uint16_t *units, int32_t length,
                                      const char *source) {
  if ((uint32_t)length > TSLLVM_MAX_STRING_LENGTH) {
    range_error("Invalid string length");
    return 0;
  }
  tsstr *text = str_alloc((uint32_t)length);
  memcpy(text->units, units, (size_t)length * sizeof *units);
  return intl_append_part_with(*(tsv *)result, type, from_str(text), "source",
                               source ? from_str(ascii(source))
                                      : TSV_UNDEFINED);
}

static int32_t intl_copy_utf16_result(void *out, const char *type,
                                      const uint16_t *units, int32_t length,
                                      const char *source) {
  (void)type;
  (void)source;
  if ((uint32_t)length > TSLLVM_MAX_STRING_LENGTH) {
    range_error("Invalid string length");
    return 0;
  }
  tsstr *text = str_alloc((uint32_t)length);
  memcpy(text->units, units, (size_t)length * sizeof *units);
  *(tsv *)out = from_str(text);
  return 1;
}
