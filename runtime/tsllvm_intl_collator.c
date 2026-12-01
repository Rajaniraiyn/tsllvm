// Included by tsllvm_rt.c. The function pointer selects the linked provider.
#include "tsllvm_icu_collator.h"

typedef int32_t (*intl_compare_fn)(int32_t, const char *, const uint16_t *,
                                   int32_t, const uint16_t *, int32_t);
typedef int32_t (*intl_compare_at_locale_fn)(const char *, const uint16_t *,
                                             int32_t, const uint16_t *,
                                             int32_t);
typedef char *(*intl_collator_resolver)(const char *const *, size_t, int32_t,
                                        const char *, char **);

static int32_t collation_switch(tsv options, const char *key) {
  tsv value = get_property(options, ascii(key));
  if (value == TSV_EXCEPTION)
    return -1;
  if (value == TSV_UNDEFINED)
    return TSLLVM_ICU_SWITCH_DEFAULT;
  return truthy(value) ? TSLLVM_ICU_SWITCH_ON : TSLLVM_ICU_SWITCH_OFF;
}

static bool collation_option(tsv options, char **out) {
  tsv value = get_property(options, ascii("collation"));
  if (value == TSV_EXCEPTION)
    return false;
  if (value == TSV_UNDEFINED)
    return true;
  tsstr *text = to_string(value);
  if (!text)
    return false;
  if (!intl_unicode_type(text)) {
    tsstr *message = str_concat(ascii("Invalid collation : "), text);
    if (message)
      throw_boxed_error(RANGE_ERROR, from_str(message));
    return false;
  }
  *out = copy_intl_locale(from_str(text));
  if (!*out) {
    range_error("ICU error");
    return false;
  }
  return true;
}

static int32_t read_collator_options(tsv input, const char *method,
                                     char **collation) {
  static const char *const usages[] = {"sort", "search"};
  static const char *const cases[] = {NULL, "false", "upper", "lower"};
  static const char *const sensitivities[] = {NULL, "base", "accent", "case",
                                              "variant"};
  tsv options = intl_coerce_options(input, method);
  if (options == TSV_EXCEPTION)
    return -1;
  if (options == TSV_UNDEFINED)
    return 0;
  int32_t usage = intl_string_option(options, method, "usage", usages, 2, 0);
  if (usage < 0 || !intl_validate_locale_matcher(options, method) ||
      !collation_option(options, collation))
    return -1;
  int32_t numeric = collation_switch(options, "numeric");
  if (numeric < 0)
    return -1;
  int32_t first = intl_string_option(options, method, "caseFirst", cases, 4, 0);
  if (first < 0)
    return -1;
  int32_t sensitivity =
      intl_string_option(options, method, "sensitivity", sensitivities, 5, 0);
  if (sensitivity < 0)
    return -1;
  int32_t punctuation = collation_switch(options, "ignorePunctuation");
  if (punctuation < 0)
    return -1;
  return (usage ? TSLLVM_ICU_COLLATOR_SEARCH : 0) | sensitivity | (first << 3) |
         (numeric << 5) | (punctuation << 7);
}

static tsv configure_intl_collator(intl_canonicalizer canonicalize,
                                   intl_collator_resolver resolve,
                                   const char *method, tsv locales, tsv options,
                                   tsv *resolved_locale) {
  intl_locale_list list = {0};
  if (!gather_locales(canonicalize, locales, &list)) {
    free_locale_list(&list);
    return TSV_EXCEPTION;
  }
  char *collation = NULL;
  char *tag = NULL;
  int32_t flags = read_collator_options(options, method, &collation);
  char *locale = flags >= 0
                     ? resolve((const char *const *)list.tags, list.count,
                               flags, collation, resolved_locale ? &tag : NULL)
                     : NULL;
  free_locale_list(&list);
  free(collation);
  if (flags < 0)
    return TSV_EXCEPTION;
  if (!locale)
    return range_error("ICU error");
  tsv result = from_str(str_from_ascii(locale, strlen(locale)));
  free(locale);
  if (resolved_locale) {
    *resolved_locale = from_str(str_from_ascii(tag, strlen(tag)));
    free(tag);
  }
  return result;
}

tsv tsllvm_rt_intl_collator_options(intl_canonicalizer canonicalize,
                                    intl_collator_resolver resolve,
                                    const char *method, tsv locales,
                                    tsv options) {
  return configure_intl_collator(canonicalize, resolve, method, locales,
                                 options, NULL);
}

static tsv collator_result(int32_t result) {
  if (result == INT32_MIN) {
    tsllvm_rt_throw_error("Error", 5, "ICU error", 9);
    return TSV_EXCEPTION;
  }
  return from_d(result);
}

tsv tsllvm_rt_intl_collator_en_us(intl_compare_fn compare, int32_t options,
                                  const char *collation, tsv left, tsv right) {
  tsstr *left_string = to_string(left);
  if (!left_string)
    return TSV_EXCEPTION;
  tsstr *right_string = to_string(right);
  if (!right_string)
    return TSV_EXCEPTION;

  int32_t result =
      compare(options, collation, left_string->units, left_string->len,
              right_string->units, right_string->len);
  return collator_result(result);
}

tsv tsllvm_rt_intl_collator_at_locale(intl_compare_at_locale_fn compare,
                                      tsv locale, tsv left, tsv right) {
  tsstr *left_string = to_string(left);
  if (!left_string)
    return TSV_EXCEPTION;
  tsstr *right_string = to_string(right);
  if (!right_string)
    return TSV_EXCEPTION;

  char *ascii_tag = copy_intl_locale(locale);
  if (!ascii_tag)
    return collator_result(INT32_MIN);
  int32_t result = compare(ascii_tag, left_string->units, left_string->len,
                           right_string->units, right_string->len);
  free(ascii_tag);
  return collator_result(result);
}

tsv tsllvm_rt_intl_locale_compare_lookup(tsv receiver) {
  if (is_str(receiver))
    return TSV_HOLE;
  tsv method =
      tsllvm_rt_object_get(receiver, from_str(ascii("localeCompare")), NULL);
  if (is_object(receiver) && as_object(receiver)->has_wrapped &&
      is_str(as_object(receiver)->wrapped) && is_function(method) &&
      !is_proxy(method) && as_function(method)->code == string_locale_compare)
    return TSV_HOLE;
  return method;
}

static tsv compare_locale_strings(intl_canonicalizer canonicalize,
                                  intl_collator_resolver resolve,
                                  intl_compare_at_locale_fn compare,
                                  tsv receiver, const tsv *args,
                                  uint64_t count) {
  if (nullish(receiver))
    return type_error(
        "String.prototype.localeCompare called on null or undefined");
  tsstr *left = to_string(receiver);
  if (!left)
    return TSV_EXCEPTION;
  tsstr *right = to_string(tsllvm_rt_arg(args, count, 0));
  if (!right)
    return TSV_EXCEPTION;
  if (!compare)
    return range_error("ICU error");
  tsv configuration = configure_intl_collator(
      canonicalize, resolve, "String.prototype.localeCompare",
      tsllvm_rt_arg(args, count, 1), tsllvm_rt_arg(args, count, 2), NULL);
  if (configuration == TSV_EXCEPTION)
    return configuration;
  return tsllvm_rt_intl_collator_at_locale(compare, configuration,
                                           from_str(left), from_str(right));
}

tsv tsllvm_rt_intl_locale_compare_invoke(intl_canonicalizer canonicalize,
                                         intl_collator_resolver resolve,
                                         intl_compare_at_locale_fn compare,
                                         tsv callee, tsv receiver,
                                         const tsv *args, uint64_t count,
                                         const uint8_t *label,
                                         int64_t label_length) {
  if (callee != TSV_HOLE)
    return tsllvm_rt_invoke(callee, receiver, args, count, label, label_length);
  return compare_locale_strings(canonicalize, resolve, compare, receiver, args,
                                count);
}
