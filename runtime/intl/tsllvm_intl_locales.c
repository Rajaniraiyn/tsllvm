// Included after the shared array and object implementations.
#include "../icu/tsllvm_icu_locale.h"

typedef enum tsllvm_icu_locale_status (*intl_canonicalizer)(const uint16_t *,
                                                            uint32_t, char **);
typedef enum tsllvm_icu_locale_status (*intl_locale_getter)(const uint16_t *,
                                                            uint32_t, int32_t,
                                                            char **);

static const char locale_tag_slot[] = "Intl.Locale.tag";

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

static tsstr *locale_as_string(tsv value, bool constructor) {
  if (value == TSV_EXCEPTION)
    return NULL;
  if (!is_str(value) && !is_object(value)) {
    type_error(constructor ? "First argument to Intl.Locale constructor can't "
                             "be empty or missing"
                           : "Language ID should be string or object.");
    return NULL;
  }
  tsv tag = intl_private_value(value, locale_tag_slot);
  return tag == TSV_UNDEFINED ? to_string(value) : as_str(tag);
}

static bool locale_constructor_nonempty(const tsstr *tag) {
  if (tag->len == 0) {
    range_error(
        "First argument to Intl.Locale constructor can't be empty or missing");
    return false;
  }
  return true;
}

static tsstr *locale_input(tsv value, bool constructor) {
  tsstr *tag = locale_as_string(value, constructor);
  return tag && (!constructor || locale_constructor_nonempty(tag)) ? tag : NULL;
}

static char *canonicalize_locale_text(intl_canonicalizer canonicalize,
                                      tsstr *tag, bool constructor) {
  char *canonical = NULL;
  switch (canonicalize(tag->units, tag->len, &canonical)) {
  case TSLLVM_ICU_LOCALE_INVALID:
    if (constructor)
      range_error("Incorrect locale information provided");
    else
      invalid_locale_tag(tag);
    return NULL;
  case TSLLVM_ICU_LOCALE_ERROR:
    range_error("ICU error");
    return NULL;
  case TSLLVM_ICU_LOCALE_OK:
    return canonical;
  }
  fatal("invalid ICU locale status");
}

static char *canonical_locale_tag(intl_canonicalizer canonicalize, tsv value,
                                  bool constructor) {
  tsstr *tag = locale_input(value, constructor);
  return tag ? canonicalize_locale_text(canonicalize, tag, constructor) : NULL;
}

tsv tsllvm_rt_intl_locale_to_string(intl_canonicalizer canonicalize, tsv tag) {
  char *canonical = canonical_locale_tag(canonicalize, tag, true);
  if (!canonical)
    return TSV_EXCEPTION;
  tsstr *name = str_from_ascii(canonical, strlen(canonical));
  free(canonical);
  return from_str(name);
}

typedef char *(*intl_locale_transform)(const char *, int32_t);

tsv tsllvm_rt_intl_locale_transform(intl_locale_transform transform, tsv tag,
                                    int32_t maximize) {
  char *source = copy_intl_locale(tag);
  if (!source)
    return range_error("ICU error");
  char *result = transform(source, maximize);
  free(source);
  if (!result)
    return range_error("Incorrect locale information provided");
  tsstr *text = str_from_ascii(result, strlen(result));
  free(result);
  return from_str(text);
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
  size_t count, capacity;
  char **tags RT_COUNTED_BY(capacity);
} intl_locale_list;

static void free_locale_list(intl_locale_list *list) {
  for (size_t i = 0; i < list->count; ++i)
    free(list->tags[i]);
  free(list->tags);
}

static bool append_locale(intl_canonicalizer canonicalize,
                          intl_locale_list *list, tsv value) {
  char *tag = canonical_locale_tag(canonicalize, value, false);
  if (!tag)
    return false;
  for (size_t i = 0; i < list->count; ++i) {
    if (strcmp(list->tags[i], tag) == 0) {
      free(tag);
      return true;
    }
  }
  if (list->count == list->capacity) {
    if (list->capacity > SIZE_MAX / (2 * sizeof *list->tags)) {
      free(tag);
      range_error("Invalid array length");
      return false;
    }
    size_t capacity = list->capacity ? list->capacity * 2 : 8;
    char **tags = realloc(list->tags, capacity * sizeof *tags);
    if (!tags) {
      free(tag);
      range_error("Invalid array length");
      return false;
    }
    list->tags = tags;
    list->capacity = capacity;
  }
  list->tags[list->count++] = tag;
  return true;
}

static bool gather_locale_list(intl_canonicalizer canonicalize, tsv locales,
                               intl_locale_list *list, bool first_only) {
  if (locales == TSV_UNDEFINED)
    return true;
  if (is_str(locales) || intl_private_slot(locales, locale_tag_slot))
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
    if (first_only && list->count)
      return true;
  }
  return true;
}

static bool gather_locales(intl_canonicalizer canonicalize, tsv locales,
                           intl_locale_list *list) {
  return gather_locale_list(canonicalize, locales, list, false);
}

tsv tsllvm_rt_intl_canonicalize_locales(intl_canonicalizer canonicalize,
                                        tsv locales) {
  intl_locale_list list = {0};
  if (!gather_locales(canonicalize, locales, &list)) {
    free_locale_list(&list);
    return TSV_EXCEPTION;
  }
  tsv result = tsllvm_rt_array_new();
  for (size_t i = 0; i < list.count; ++i) {
    const char *tag = list.tags[i];
    if (tsllvm_rt_array_append(result,
                               from_str(str_from_ascii(tag, strlen(tag)))) ==
        TSV_EXCEPTION) {
      result = TSV_EXCEPTION;
      break;
    }
  }
  free_locale_list(&list);
  return result;
}

typedef char *(*intl_locale_resolver)(const char *const *, size_t);

tsv tsllvm_rt_intl_resolve_locale(intl_canonicalizer canonicalize,
                                  intl_locale_resolver resolve, tsv locales) {
  intl_locale_list list = {0};
  if (!gather_locales(canonicalize, locales, &list)) {
    free_locale_list(&list);
    return TSV_EXCEPTION;
  }
  char *selected = resolve((const char *const *)list.tags, list.count);
  free_locale_list(&list);
  if (!selected)
    return range_error("ICU error");
  tsstr *result = str_from_ascii(selected, strlen(selected));
  free(selected);
  return from_str(result);
}

typedef int32_t (*intl_locale_support)(const char *);

static bool supported_locale_options(tsv options, const char *method) {
  tsv object = intl_coerce_options(options, method);
  return object == TSV_UNDEFINED ||
         (object != TSV_EXCEPTION &&
          intl_validate_locale_matcher(object, method));
}

static tsv supported_locales(intl_locale_support supports,
                             const intl_locale_list *list) {
  tsv result = tsllvm_rt_array_new();
  for (size_t i = 0; i < list->count; ++i) {
    const char *tag = list->tags[i];
    int32_t supported = supports(tag);
    if (supported < 0)
      return range_error("ICU error");
    if (supported && tsllvm_rt_array_append(
                         result, from_str(str_from_ascii(tag, strlen(tag)))) ==
                         TSV_EXCEPTION)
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
  free_locale_list(&list);
  return result;
}

// Every realm in the compiled image uses the same linked provider.
static intl_canonicalizer intl_canonicalizer_provider;

static tsv intl_call_canonicalizer(tsv self, tsv receiver, const tsv *args,
                                   uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return tsllvm_rt_intl_canonicalize_locales(intl_canonicalizer_provider,
                                             tsllvm_rt_arg(args, count, 0));
}

tsv tsllvm_rt_intl_canonicalizer_value(intl_canonicalizer canonicalize) {
  tsv *slot = &REALM_STATE(intl_canonicalizer_function);
  if (!*slot) {
    intl_canonicalizer_provider = canonicalize;
    *slot = native(intl_call_canonicalizer, "getCanonicalLocales", 1);
  }
  return *slot;
}
