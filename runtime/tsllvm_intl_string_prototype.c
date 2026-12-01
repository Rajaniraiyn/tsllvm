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
