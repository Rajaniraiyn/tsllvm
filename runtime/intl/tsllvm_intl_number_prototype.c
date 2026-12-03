// Included after the shared NumberFormat implementation.
static tsv primitive_number_locale_string(tsv receiver, const tsv *args,
                                          uint64_t count, bool bigint) {
  tsv value = unbox(receiver);
  if (bigint && !is_bigint(value))
    return type_error(
        "BigInt.prototype.toLocaleString requires that 'this' be a BigInt");
  if (!bigint && !is_num(value))
    return type_error(
        "Number.prototype.toLocaleString requires that 'this' be a Number");
  if (!intl_number_provider.format)
    return range_error("ICU error");
  const char *method = bigint ? "BigInt.prototype.toLocaleString"
                              : "Number.prototype.toLocaleString";
  tsv skeleton;
  tsv locale = configure_intl_number(
      intl_number_provider.canonicalize, intl_number_provider.resolve,
      intl_number_provider.currency_size, method, tsllvm_rt_arg(args, count, 0),
      tsllvm_rt_arg(args, count, 1), &skeleton, NULL, NULL);
  return locale == TSV_EXCEPTION
             ? locale
             : tsllvm_rt_intl_number_configured(intl_number_provider.format,
                                                locale, skeleton, value);
}

static tsv number_locale_string(tsv self, tsv receiver, const tsv *args,
                                uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  return primitive_number_locale_string(receiver, args, count, false);
}

static tsv bigint_locale_string(tsv self, tsv receiver, const tsv *args,
                                uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  return primitive_number_locale_string(receiver, args, count, true);
}
