// Included by tsllvm_rt.c after the ordinary object runtime.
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

static int32_t intl_string_option(tsv object, const char *service,
                                  const char *property,
                                  const char *const *choices, size_t count,
                                  int32_t default_value) {
  tsv value = get_property(object, ascii(property));
  if (value == TSV_EXCEPTION)
    return -1;
  if (value == TSV_UNDEFINED)
    return default_value;
  tsstr *text = to_string(value);
  if (!text)
    return -1;
  for (size_t i = 0; i < count; ++i)
    if (str_eq(text, ascii(choices[i])))
      return (int32_t)i;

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
  return -1;
}

static bool intl_validate_locale_matcher(tsv options, const char *service) {
  static const char *const matchers[] = {"lookup", "best fit"};
  return intl_string_option(options, service, "localeMatcher", matchers, 2,
                            1) >= 0;
}
