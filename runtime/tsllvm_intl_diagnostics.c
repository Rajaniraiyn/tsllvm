// Included by tsllvm_rt.c. These descriptions never invoke user accessors.
static tsv intl_diagnostic_data(tsv receiver, tsstr *key) {
  uint64_t slot;
  tsobject *holder = lookup(receiver, key, &slot);
  if (!holder || (slot_flags(holder, slot) & (ACCESSOR | NAMESPACE_EXPORT)))
    return TSV_UNDEFINED;
  return get_own(holder, slot, receiver);
}

static tsstr *bracket_value(tsstr *prefix, tsstr *value, tsstr *suffix) {
  tsstr *start = str_concat(prefix, value);
  return start ? str_concat(start, suffix) : NULL;
}

static tsstr *intl_value_description(tsv value) {
  while (is_proxy(value))
    value = *proxy_target_slot(value);
  if (!is_object(value) || is_function(value)) {
    tsstr *text = diagnostic_value(value);
    if (!text)
      return NULL;
    if (is_function(value) && text->len > 128)
      return str_concat(
          str_concat(string_slice(text, 0, 111), ascii("...<omitted>...")),
          string_slice(text, text->len - 2, text->len));
    if (is_symbol(value) && text->len > 136)
      return str_concat(
          str_concat(string_slice(text, 0, 63), ascii("...<omitted>...")),
          string_slice(text, text->len - 57, text->len));
    return text;
  }

  tsv method = intl_diagnostic_data(value, key_tostring());
  tscode entry = is_function(method) && !is_proxy(method)
                     ? as_function(method)->code
                     : NULL;
  if (is_error(value) || entry == error_tostring) {
    tsv name = intl_diagnostic_data(value, key_name());
    tsv message = intl_diagnostic_data(value, key_message());
    tsstr *name_text = is_str(name) ? as_str(name) : empty_string();
    tsstr *message_text = is_str(message) ? as_str(message) : empty_string();
    if (!name_text->len)
      return message_text;
    if (!message_text->len)
      return name_text;
    if ((uint64_t)name_text->len + message_text->len + 2 >
        TSLLVM_MAX_STRING_LENGTH)
      message_text = ascii("<a very large string>");
    return bracket_value(name_text, colon_space(), message_text);
  }
  if (entry == object_tostring) {
    tsv constructor = intl_diagnostic_data(value, key_constructor());
    if (is_function(constructor) && !is_proxy(constructor)) {
      tsv name = as_function(constructor)->name;
      if (is_str(name) && as_str(name)->len)
        return bracket_value(ascii("#<"), as_str(name), ascii(">"));
    }
  }

  tsobject *object = as_object(value);
  tsv raw = object->has_wrapped ? object->wrapped : value;
  const char *fallback = is_array(value)                       ? "Array"
                         : object->properties.arguments        ? "Arguments"
                         : is_regexp(value)                    ? "RegExp"
                         : is_date(value)                      ? "Date"
                         : is_str(raw)                         ? "String"
                         : is_num(raw)                         ? "Number"
                         : raw == TSV_TRUE || raw == TSV_FALSE ? "Boolean"
                                                               : "Object";
  if (is_typed_array(object))
    fallback = binary_elements[((tsview *)object)->type].name;
  tsv tag = intl_diagnostic_data(value, well_known_toStringTag());
  tsstr *name = is_str(tag) ? as_str(tag) : ascii(fallback);
  return bracket_value(ascii("[object "), name, ascii("]"));
}
