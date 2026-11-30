// Included by tsllvm_rt.c after the synchronous iterator runtime.
#include "tsllvm_icu_list.h"

typedef uint16_t *(*intl_list_format_fn)(const tsllvm_intl_list_item *, int32_t,
                                         int32_t, int32_t *);

tsv tsllvm_rt_intl_list_options(tsv options) {
  const char *service = "Intl.ListFormat";
  static const char *const types[] = {"conjunction", "disjunction", "unit"};
  static const char *const styles[] = {"long", "short", "narrow"};
  if (options == TSV_UNDEFINED)
    return from_d(0);
  if (!is_object(options)) {
    type_error("invalid_argument");
    return TSV_EXCEPTION;
  }
  if (!intl_validate_locale_matcher(options, service))
    return TSV_EXCEPTION;
  int32_t type = intl_string_option(options, service, "type", types, 3, 0);
  if (type < 0)
    return TSV_EXCEPTION;
  int32_t style = intl_string_option(options, service, "style", styles, 3, 0);
  if (style < 0)
    return TSV_EXCEPTION;
  return from_d(type | (style << 2));
}

static tsv list_diagnostic_data(tsv receiver, tsstr *key) {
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

static tsstr *list_value_description(tsv value) {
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

  tsv method = list_diagnostic_data(value, key_tostring());
  tscode entry = is_function(method) && !is_proxy(method)
                     ? as_function(method)->code
                     : NULL;
  if (is_error(value) || entry == error_tostring) {
    tsv name = list_diagnostic_data(value, key_name());
    tsv message = list_diagnostic_data(value, key_message());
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
    tsv constructor = list_diagnostic_data(value, key_constructor());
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
  tsv tag = list_diagnostic_data(value, well_known_toStringTag());
  tsstr *name = is_str(tag) ? as_str(tag) : ascii(fallback);
  return bracket_value(ascii("[object "), name, ascii("]"));
}

tsv tsllvm_rt_intl_list_en_us(intl_list_format_fn format, tsv options,
                              tsv iterable) {
  if (iterable == TSV_UNDEFINED)
    return from_str(empty_string());
  tsiterator_record record;
  if (!iterator_open(&record, iterable, ":", 1))
    return TSV_EXCEPTION;

  tsllvm_intl_list_item *items = NULL;
  int32_t size = 0, capacity = 0;
  tsv first = TSV_UNDEFINED;
  while (!record.done) {
    tsv value = iterator_step(&record, true);
    if (value == TSV_EXCEPTION) {
      free(items);
      return TSV_EXCEPTION;
    }
    if (record.done)
      break;
    if (!is_str(value)) {
      free(items);
      tsstr *description = list_value_description(value);
      if (description)
        PROPERTY_ERROR(ascii("Iterable yielded "), description,
                       ascii(" which is not a string"));
      return iterator_close_throw(&record, tsllvm_rt_take_exception());
    }
    if (size == capacity) {
      capacity = capacity == 0               ? 8
                 : capacity <= INT32_MAX / 2 ? capacity * 2
                                             : INT32_MAX;
      void *buffer = size == capacity
                         ? NULL
                         : realloc(items, (size_t)capacity * sizeof *items);
      if (!buffer) {
        free(items);
        range_error("Invalid string length");
        return iterator_close_throw(&record, tsllvm_rt_take_exception());
      }
      items = buffer;
    }
    if (size == 0)
      first = value;
    tsstr *string = as_str(value);
    items[size++] = (tsllvm_intl_list_item){string->units, string->len};
  }
  if (size < 2) {
    free(items);
    return size == 1 ? first : from_str(empty_string());
  }
  int32_t length = 0;
  uint16_t *units = format(items, size, (int32_t)to_d(options), &length);
  free(items);
  if (!units) {
    type_error("ICU error");
    return TSV_EXCEPTION;
  }
  if ((uint32_t)length > TSLLVM_MAX_STRING_LENGTH) {
    free(units);
    return range_error("Invalid string length");
  }
  tsstr *result = str_alloc((uint32_t)length);
  memcpy(result->units, units, (size_t)length * sizeof *units);
  free(units);
  return from_str(result);
}
