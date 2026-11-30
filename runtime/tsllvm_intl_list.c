// Included by tsllvm_rt.c after the synchronous iterator runtime.
#include "tsllvm_icu_list.h"

typedef uint16_t *(*intl_list_format_fn)(const tsllvm_intl_list_item *, int32_t,
                                         int32_t, int32_t *);
typedef int32_t (*intl_list_parts_fn)(const tsllvm_intl_list_item *, int32_t,
                                      int32_t, tsllvm_intl_list_part, void *);
typedef uint16_t *(*intl_list_format_at_locale_fn)(
    const char *, const tsllvm_intl_list_item *, int32_t, int32_t, int32_t *);
typedef int32_t (*intl_list_parts_at_locale_fn)(const char *,
                                                const tsllvm_intl_list_item *,
                                                int32_t, int32_t,
                                                tsllvm_intl_list_part, void *);

static bool list_validate_matcher(tsv options) {
  if (!is_object(options)) {
    type_error("invalid_argument");
    return false;
  }
  return intl_validate_locale_matcher(options, "Intl.ListFormat");
}

static const char *const intl_list_types[] = {"conjunction", "disjunction",
                                              "unit"};
static const char *const intl_list_styles[] = {"long", "short", "narrow"};

tsv tsllvm_rt_intl_list_style(tsv options) {
  const char *service = "Intl.ListFormat";
  if (options == TSV_UNDEFINED)
    return from_d(0);
  int32_t type =
      intl_string_option(options, service, "type", intl_list_types, 3, 0);
  if (type < 0)
    return TSV_EXCEPTION;
  int32_t style =
      intl_string_option(options, service, "style", intl_list_styles, 3, 0);
  if (style < 0)
    return TSV_EXCEPTION;
  return from_d(type | (style << 2));
}

tsv tsllvm_rt_intl_list_options(tsv options) {
  if (options != TSV_UNDEFINED && !list_validate_matcher(options))
    return TSV_EXCEPTION;
  return tsllvm_rt_intl_list_style(options);
}

tsv tsllvm_rt_intl_list_resolve_locale(intl_canonicalizer canonicalize,
                                       intl_locale_resolver resolve,
                                       tsv locales, tsv options) {
  intl_locale_list list = {0};
  if (!gather_locales(canonicalize, locales, &list) ||
      (options != TSV_UNDEFINED && !list_validate_matcher(options))) {
    free_locale_list(&list);
    return TSV_EXCEPTION;
  }
  char *locale = resolve((const char *const *)list.tags, list.count);
  free_locale_list(&list);
  if (!locale)
    return range_error("ICU error");
  tsv result = from_str(str_from_ascii(locale, strlen(locale)));
  free(locale);
  return result;
}

typedef struct {
  tsllvm_intl_list_item *items;
  int32_t size;
  tsv first;
} intl_list_values;

static bool collect_list_values(tsv iterable, intl_list_values *values) {
  if (iterable == TSV_UNDEFINED)
    return true;
  tsiterator_record record;
  if (!iterator_open(&record, iterable, ":", 1))
    return false;

  tsllvm_intl_list_item *items = NULL;
  int32_t size = 0, capacity = 0;
  while (!record.done) {
    tsv value = iterator_step(&record, true);
    if (value == TSV_EXCEPTION) {
      free(items);
      return false;
    }
    if (record.done)
      break;
    if (!is_str(value)) {
      free(items);
      tsstr *description = intl_value_description(value);
      if (description)
        PROPERTY_ERROR(ascii("Iterable yielded "), description,
                       ascii(" which is not a string"));
      iterator_close_throw(&record, tsllvm_rt_take_exception());
      return false;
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
        iterator_close_throw(&record, tsllvm_rt_take_exception());
        return false;
      }
      items = buffer;
    }
    if (size == 0)
      values->first = value;
    tsstr *string = as_str(value);
    items[size++] = (tsllvm_intl_list_item){string->units, string->len};
  }
  values->items = items;
  values->size = size;
  return true;
}

static tsv list_format(intl_list_format_fn fixed,
                       intl_list_format_at_locale_fn format, const char *locale,
                       tsv options, tsv iterable) {
  intl_list_values values = {0};
  if (!collect_list_values(iterable, &values))
    return TSV_EXCEPTION;
  if (values.size < 2) {
    free(values.items);
    return values.size == 1 ? values.first : from_str(empty_string());
  }
  int32_t length = 0;
  int32_t flags = (int32_t)to_d(options);
  uint16_t *units =
      fixed ? fixed(values.items, values.size, flags, &length)
            : format(locale, values.items, values.size, flags, &length);
  free(values.items);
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

tsv tsllvm_rt_intl_list_en_us(intl_list_format_fn format, tsv options,
                              tsv iterable) {
  return list_format(format, NULL, NULL, options, iterable);
}

tsv tsllvm_rt_intl_list_at_locale(intl_list_format_at_locale_fn format,
                                  tsv locale, tsv options, tsv iterable) {
  char *tag = copy_intl_locale(locale);
  if (!tag)
    return range_error("ICU error");
  tsv result = list_format(NULL, format, tag, options, iterable);
  free(tag);
  return result;
}

static bool append_list_part(tsv array, bool element, tsv text) {
  tsv part = tsllvm_rt_object_new();
  define(as_object(part), ascii("type"),
         from_str(ascii(element ? "element" : "literal")), DATA_PROPERTY);
  define(as_object(part), ascii("value"), text, DATA_PROPERTY);
  return tsllvm_rt_array_append(array, part) != TSV_EXCEPTION;
}

static int32_t add_list_part(void *result, const uint16_t *units,
                             int32_t length, int32_t element) {
  if ((uint32_t)length > TSLLVM_MAX_STRING_LENGTH) {
    range_error("Invalid string length");
    return 0;
  }
  tsstr *text = str_alloc((uint32_t)length);
  memcpy(text->units, units, (size_t)length * sizeof *units);
  return append_list_part(*(tsv *)result, element != 0, from_str(text));
}

static tsv list_parts(intl_list_parts_fn fixed,
                      intl_list_parts_at_locale_fn format, const char *locale,
                      tsv options, tsv iterable) {
  intl_list_values values = {0};
  if (!collect_list_values(iterable, &values))
    return TSV_EXCEPTION;
  tsv array = tsllvm_rt_array_new();
  if (values.size < 2) {
    free(values.items);
    if (values.size == 1 && as_str(values.first)->len &&
        !append_list_part(array, true, values.first))
      return TSV_EXCEPTION;
    return array;
  }
  int32_t flags = (int32_t)to_d(options);
  int32_t success =
      fixed ? fixed(values.items, values.size, flags, add_list_part, &array)
            : format(locale, values.items, values.size, flags, add_list_part,
                     &array);
  free(values.items);
  if (success)
    return array;
  if (pending_exception == TSV_HOLE)
    type_error("ICU error");
  return TSV_EXCEPTION;
}

tsv tsllvm_rt_intl_list_parts_en_us(intl_list_parts_fn format, tsv options,
                                    tsv iterable) {
  return list_parts(format, NULL, NULL, options, iterable);
}

tsv tsllvm_rt_intl_list_parts_at_locale(intl_list_parts_at_locale_fn format,
                                        tsv locale, tsv options, tsv iterable) {
  char *tag = copy_intl_locale(locale);
  if (!tag)
    return range_error("ICU error");
  tsv result = list_parts(NULL, format, tag, options, iterable);
  free(tag);
  return result;
}
