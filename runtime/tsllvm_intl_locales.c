// Included after the shared array and object implementations.
#include "tsllvm_icu_locale.h"

typedef enum tsllvm_icu_locale_status (*intl_canonicalizer)(const uint16_t *,
                                                            uint32_t, char **);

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

static tsv canonical_locale_name(intl_canonicalizer canonicalize, tsv value,
                                 bool constructor) {
  if (value == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  if (!is_str(value) && !is_object(value)) {
    type_error(constructor ? "First argument to Intl.Locale constructor can't "
                             "be empty or missing"
                           : "Language ID should be string or object.");
    return TSV_EXCEPTION;
  }
  tsstr *tag = to_string(value);
  if (!tag)
    return TSV_EXCEPTION;
  if (constructor && tag->len == 0)
    return string_range_error(
        "First argument to Intl.Locale constructor can't be empty or missing");

  char *canonical = NULL;
  switch (canonicalize(tag->units, tag->len, &canonical)) {
  case TSLLVM_ICU_LOCALE_INVALID:
    return constructor
               ? string_range_error("Incorrect locale information provided")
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

static tsv append_locale(intl_canonicalizer canonicalize, tsv array,
                         tsv value) {
  tsv name = canonical_locale_name(canonicalize, value, false);
  if (name == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  tsarray *seen = (tsarray *)as_object(array);
  for (uint32_t i = 0; i < seen->length; ++i)
    if (str_eq(as_str(dense_get(seen, i)), as_str(name)))
      return array;
  return tsllvm_rt_array_append(array, name);
}

tsv tsllvm_rt_intl_canonicalize_locales(intl_canonicalizer canonicalize,
                                        tsv locales) {
  tsv result = tsllvm_rt_array_new();
  if (locales == TSV_UNDEFINED)
    return result;
  if (is_str(locales))
    return append_locale(canonicalize, result, locales);
  if (locales == TSV_NULL) {
    type_error("Cannot convert undefined or null to object");
    return TSV_EXCEPTION;
  }
  tsv object = to_object(locales);
  uint64_t length;
  if (!array_length_of(object, &length, NULL))
    return TSV_EXCEPTION;
  // The pinned Node profile uses a saturating uint32 length for locale lists.
  if (length > UINT32_MAX)
    length = UINT32_MAX;
  for (uint64_t i = 0; i < length; ++i) {
    tsstr *key = num_to_str((double)i);
    tsv present = has_property(object, key);
    if (present == TSV_EXCEPTION)
      return present;
    if (present == TSV_TRUE &&
        append_locale(canonicalize, result, get_property(object, key)) ==
            TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
  return result;
}
