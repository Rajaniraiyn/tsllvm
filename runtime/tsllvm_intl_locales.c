// Included after the shared array and object implementations.
#include "tsllvm_icu_locale.h"

typedef enum tsllvm_icu_locale_status (*intl_canonicalizer)(const uint16_t *,
                                                            uint32_t, char **);
typedef enum tsllvm_icu_locale_status (*intl_locale_getter)(const uint16_t *,
                                                            uint32_t, int32_t,
                                                            char **);

static bool unpaired_locale_unit(const tsstr *tag, uint32_t index) {
  uint16_t unit = tag->units[index];
  if (unit >= 0xd800 && unit < 0xdc00)
    return index + 1 >= tag->len || tag->units[index + 1] < 0xdc00 ||
           tag->units[index + 1] > 0xdfff;
  return unit >= 0xdc00 && unit <= 0xdfff &&
         (index == 0 || tag->units[index - 1] < 0xd800 ||
          tag->units[index - 1] >= 0xdc00);
}

static tsv invalid_locale_tag(tsstr *tag) {
  uint64_t length = tag->len;
  for (uint32_t i = 0; i < tag->len; ++i)
    if (unpaired_locale_unit(tag, i))
      length += 2;
  if (length > TSLLVM_MAX_STRING_LENGTH)
    return range_error("Invalid string length");
  tsstr *display = str_alloc((uint32_t)length);
  uint32_t out = 0;
  for (uint32_t i = 0; i < tag->len; ++i) {
    if (unpaired_locale_unit(tag, i)) {
      // Node's tag diagnostic decodes each invalid WTF-8 byte separately.
      display->units[out++] = 0xfffd;
      display->units[out++] = 0xfffd;
      display->units[out++] = 0xfffd;
    } else {
      display->units[out++] = tag->units[i] == 0 ? ' ' : tag->units[i];
    }
  }
  tsstr *message = str_concat(ascii("Invalid language tag: "), display);
  if (message)
    return throw_boxed_error(RANGE_ERROR, from_str(message));
  return TSV_EXCEPTION;
}

static tsstr *locale_input(tsv value, bool constructor) {
  if (value == TSV_EXCEPTION)
    return NULL;
  if (!is_str(value) && !is_object(value)) {
    type_error(constructor ? "First argument to Intl.Locale constructor can't "
                             "be empty or missing"
                           : "Language ID should be string or object.");
    return NULL;
  }
  tsstr *tag = to_string(value);
  if (!tag)
    return NULL;
  if (constructor && tag->len == 0) {
    range_error(
        "First argument to Intl.Locale constructor can't be empty or missing");
    return NULL;
  }
  return tag;
}

static tsv canonical_locale_name(intl_canonicalizer canonicalize, tsv value,
                                 bool constructor) {
  tsstr *tag = locale_input(value, constructor);
  if (!tag)
    return TSV_EXCEPTION;

  char *canonical = NULL;
  switch (canonicalize(tag->units, tag->len, &canonical)) {
  case TSLLVM_ICU_LOCALE_INVALID:
    return constructor ? range_error("Incorrect locale information provided")
                       : invalid_locale_tag(tag);
  case TSLLVM_ICU_LOCALE_ERROR:
    tsllvm_rt_throw_error("RangeError", 10, "ICU error", 9);
    return TSV_EXCEPTION;
  case TSLLVM_ICU_LOCALE_OK:
    break;
  }

  tsstr *name = str_from_ascii(canonical, strlen(canonical));
  free(canonical);
  return from_str(name);
}

tsv tsllvm_rt_intl_locale_to_string(intl_canonicalizer canonicalize, tsv tag) {
  return canonical_locale_name(canonicalize, tag, true);
}

tsv tsllvm_rt_intl_locale_property(intl_locale_getter inspect, tsv value,
                                   int32_t property) {
  tsstr *tag = locale_input(value, true);
  if (!tag)
    return TSV_EXCEPTION;
  char *text = NULL;
  switch (inspect(tag->units, tag->len, property, &text)) {
  case TSLLVM_ICU_LOCALE_INVALID:
    return range_error("Incorrect locale information provided");
  case TSLLVM_ICU_LOCALE_ERROR:
    return range_error("ICU error");
  case TSLLVM_ICU_LOCALE_OK:
    break;
  }
  tsv result = TSV_UNDEFINED;
  if (property == TSLLVM_LOCALE_NUMERIC)
    result = text && strcmp(text, "true") == 0 ? TSV_TRUE : TSV_FALSE;
  else if (text)
    result = from_str(str_from_ascii(text, strlen(text)));
  free(text);
  return result;
}

typedef struct {
  tsstr **tags;
  size_t count, capacity;
} intl_locale_list;

static bool append_locale(intl_canonicalizer canonicalize,
                          intl_locale_list *list, tsv value) {
  tsv name = canonical_locale_name(canonicalize, value, false);
  if (name == TSV_EXCEPTION)
    return false;
  tsstr *tag = as_str(name);
  for (size_t i = 0; i < list->count; ++i)
    if (str_eq(list->tags[i], tag))
      return true;
  if (list->count == list->capacity) {
    if (list->capacity > SIZE_MAX / (2 * sizeof *list->tags)) {
      range_error("Invalid array length");
      return false;
    }
    size_t capacity = list->capacity ? list->capacity * 2 : 8;
    tsstr **tags = realloc(list->tags, capacity * sizeof *tags);
    if (!tags) {
      range_error("Invalid array length");
      return false;
    }
    list->tags = tags;
    list->capacity = capacity;
  }
  list->tags[list->count++] = tag;
  return true;
}

static bool gather_locales(intl_canonicalizer canonicalize, tsv locales,
                           intl_locale_list *list) {
  if (locales == TSV_UNDEFINED)
    return true;
  if (is_str(locales))
    return append_locale(canonicalize, list, locales);
  if (locales == TSV_NULL) {
    type_error("Cannot convert undefined or null to object");
    return false;
  }
  tsv object = to_object(locales);
  uint64_t length;
  if (!array_length_of(object, &length, NULL))
    return false;
  // The pinned Node profile uses a saturating uint32 length for locale lists.
  if (length > UINT32_MAX)
    length = UINT32_MAX;
  for (uint64_t i = 0; i < length; ++i) {
    tsstr *key = num_to_str((double)i);
    tsv present = has_property(object, key);
    if (present == TSV_EXCEPTION)
      return false;
    if (present == TSV_TRUE &&
        !append_locale(canonicalize, list, get_property(object, key)))
      return false;
  }
  return true;
}

tsv tsllvm_rt_intl_canonicalize_locales(intl_canonicalizer canonicalize,
                                        tsv locales) {
  intl_locale_list list = {0};
  if (!gather_locales(canonicalize, locales, &list)) {
    free(list.tags);
    return TSV_EXCEPTION;
  }
  tsv result = tsllvm_rt_array_new();
  for (size_t i = 0; i < list.count; ++i) {
    if (tsllvm_rt_array_append(result, from_str(list.tags[i])) ==
        TSV_EXCEPTION) {
      result = TSV_EXCEPTION;
      break;
    }
  }
  free(list.tags);
  return result;
}

typedef char *(*intl_locale_resolver)(const char *const *, size_t);

static char *select_intl_locale(intl_locale_resolver resolve,
                                const intl_locale_list *list) {
  if (!list->count)
    return resolve(NULL, 0);
  size_t size = 0;
  for (size_t i = 0; i < list->count; ++i) {
    size_t bytes = (size_t)list->tags[i]->len + 1;
    if (size > SIZE_MAX - bytes)
      return NULL;
    size += bytes;
  }
  char *data = malloc(size);
  const char **requests = malloc(list->count * sizeof(*requests));
  if (!data || !requests) {
    free(data);
    free(requests);
    return NULL;
  }
  char *write = data;
  for (size_t i = 0; i < list->count; ++i) {
    tsstr *tag = list->tags[i];
    requests[i] = write;
    for (uint32_t j = 0; j < tag->len; ++j)
      *write++ = (char)tag->units[j];
    *write++ = 0;
  }
  char *selected = resolve(requests, list->count);
  free(data);
  free(requests);
  return selected;
}

tsv tsllvm_rt_intl_resolve_locale(intl_canonicalizer canonicalize,
                                  intl_locale_resolver resolve, tsv locales) {
  intl_locale_list list = {0};
  if (!gather_locales(canonicalize, locales, &list)) {
    free(list.tags);
    return TSV_EXCEPTION;
  }
  char *selected = select_intl_locale(resolve, &list);
  free(list.tags);
  if (!selected)
    return range_error("ICU error");
  tsstr *result = str_from_ascii(selected, strlen(selected));
  free(selected);
  return from_str(result);
}

typedef int32_t (*intl_locale_support)(const char *);

static bool supported_locale_options(tsv options, const char *method) {
  if (options == TSV_UNDEFINED)
    return true;
  if (options == TSV_NULL) {
    tsstr *message =
        str_concat(ascii(method), ascii(" called on null or undefined"));
    if (message)
      throw_boxed_error(TYPE_ERROR, from_str(message));
    return false;
  }
  tsv object = to_object(options);
  return object != TSV_EXCEPTION &&
         intl_validate_locale_matcher(object, method);
}

static tsv supported_locales(intl_locale_support supports,
                             const intl_locale_list *list) {
  tsv result = tsllvm_rt_array_new();
  for (size_t i = 0; i < list->count; ++i) {
    tsv value = from_str(list->tags[i]);
    char *tag = copy_intl_locale(value);
    if (!tag)
      return range_error("ICU error");
    int32_t supported = supports(tag);
    free(tag);
    if (supported < 0)
      return range_error("ICU error");
    if (supported && tsllvm_rt_array_append(result, value) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
  return result;
}

tsv tsllvm_rt_intl_supported_locales(intl_canonicalizer canonicalize,
                                     intl_locale_support supports,
                                     const char *method, tsv locales,
                                     tsv options) {
  intl_locale_list list = {0};
  tsv result = TSV_EXCEPTION;
  if (gather_locales(canonicalize, locales, &list) &&
      supported_locale_options(options, method))
    result = supported_locales(supports, &list);
  free(list.tags);
  return result;
}

typedef struct intl_canonical_function {
  struct intl_canonical_function *next;
  tsrealm *realm;
  tsv value;
  intl_canonicalizer canonicalize;
} intl_canonical_function;

static intl_canonical_function *intl_canonical_functions;

static tsv intl_call_canonicalizer(tsv self, tsv receiver, const tsv *args,
                                   uint64_t count, NATIVE_NEW_TARGET) {
  (void)receiver;
  for (const intl_canonical_function *entry = intl_canonical_functions; entry;
       entry = entry->next) {
    if (entry->value == self)
      return tsllvm_rt_intl_canonicalize_locales(entry->canonicalize,
                                                 tsllvm_rt_arg(args, count, 0));
  }
  fatal("missing native Intl locale-list provider");
}

tsv tsllvm_rt_intl_canonicalizer_value(intl_canonicalizer canonicalize) {
  tsrealm *realm = current_realm();
  for (const intl_canonical_function *entry = intl_canonical_functions; entry;
       entry = entry->next) {
    if (entry->realm == realm)
      return entry->value;
  }
  intl_canonical_function *entry = heap_alloc(sizeof *entry);
  *entry = (intl_canonical_function){
      intl_canonical_functions, realm,
      native(intl_call_canonicalizer, "getCanonicalLocales", 1), canonicalize};
  intl_canonical_functions = entry;
  return entry->value;
}
