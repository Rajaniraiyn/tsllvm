// Included after the shared Collator operations and provider registration.
static tsv string_locale_compare(tsv self, tsv receiver, const tsv *args,
                                 uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  if (!intl_collator_provider.compare)
    return range_error("ICU error");
  return compare_locale_strings(
      intl_collator_provider.canonicalize, intl_collator_provider.resolve,
      intl_collator_provider.compare, receiver, args, count);
}

typedef uint16_t *(*intl_locale_case_fn)(const char *, const uint16_t *,
                                         int32_t, int32_t *);

static struct {
  intl_canonicalizer canonicalize;
  intl_locale_case_fn convert;
} intl_case_provider;

void tsllvm_rt_intl_install_case_locale_provider(
    intl_canonicalizer canonicalize, intl_locale_case_fn convert) {
  intl_case_provider.canonicalize = canonicalize;
  intl_case_provider.convert = convert;
}

static tsv string_locale_upper(tsv self, tsv receiver, const tsv *args,
                               uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  if (nullish(receiver))
    return type_error(
        "String.prototype.toLocaleUpperCase called on null or undefined");
  tsstr *input = to_string(receiver);
  if (!input)
    return TSV_EXCEPTION;
  if (!intl_case_provider.convert)
    return range_error("ICU error");
  tsv locales = tsllvm_rt_arg(args, count, 0);
  intl_locale_list list = {0};
  if (!gather_locale_list(intl_case_provider.canonicalize, locales, &list,
                          true)) {
    free_locale_list(&list);
    return TSV_EXCEPTION;
  }
  int32_t length;
  const char *tag = list.count ? list.tags[0] : NULL;
  if (locales == TSV_UNDEFINED)
    tag = "";
  uint16_t *units =
      intl_case_provider.convert(tag, input->units, input->len, &length);
  free_locale_list(&list);
  if (!units)
    return range_error(length < 0 ? "Invalid string length" : "ICU error");
  bool unchanged =
      (uint32_t)length == input->len &&
      memcmp(input->units, units, (size_t)length * sizeof *units) == 0;
  tsv result = from_str(unchanged ? input : str_copy_units(units, length));
  free(units);
  return result;
}
