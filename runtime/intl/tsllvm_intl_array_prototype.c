// Included after the ordinary object, array and typed-array operations.
static tsv object_to_locale_string(tsv self, tsv receiver, const tsv *args,
                                   uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  if (nullish(receiver))
    return type_error(
        "Object.prototype.toLocaleString called on null or undefined");
  return invoke_locale_property(receiver, key_tostring(), NULL, 0);
}

static tsv join_locale_elements(tsv receiver, uint64_t length, const tsv *args,
                                uint64_t count) {
  tsv locale_args[] = {tsllvm_rt_arg(args, count, 0),
                       tsllvm_rt_arg(args, count, 1)};
  return join_elements(receiver, length, array_join_separator(), locale_args);
}

static tsv array_to_locale_string(tsv self, tsv receiver, const tsv *args,
                                  uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  tsv object = to_object(receiver);
  uint64_t length;
  if (object == TSV_EXCEPTION || !array_length_of(object, &length, NULL))
    return TSV_EXCEPTION;
  if (length > UINT32_MAX)
    return type_error("Invalid array length");
  return join_locale_elements(object, length, args, count);
}

static tsv typed_array_to_locale_string(tsv self, tsv receiver, const tsv *args,
                                        uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  if (!binary_brand(receiver, TSV_HEAP_TYPED_ARRAY)) {
    tsstr *description = intl_value_description(receiver);
    if (description)
      PROPERTY_ERROR(
          ascii("Method %TypedArray%.prototype.toLocaleString called on "
                "incompatible receiver "),
          description);
    return TSV_EXCEPTION;
  }
  uint64_t length;
  if (!typed_array_validate(receiver, &length, "toLocaleString"))
    return TSV_EXCEPTION;
  return join_locale_elements(receiver, length, args, count);
}
