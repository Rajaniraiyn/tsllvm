// Included after the ordinary object runtime.
#include "../generated/tsllvm_intl_supported_values.inc"

tsv tsllvm_rt_intl_supported_values(tsv value) {
  static const struct {
    const char *key;
    const char *values;
  } catalog[] = {
      {"calendar", intl_values_calendar},
      {"collation", intl_values_collation},
      {"currency", intl_values_currency},
      {"numberingSystem", intl_values_numberingSystem},
      {"timeZone", intl_values_timeZone},
      {"unit", intl_values_unit},
  };
  tsstr *key = to_string(value);
  if (!key)
    return TSV_EXCEPTION;
  const char *values = NULL;
  for (size_t i = 0; i < sizeof catalog / sizeof *catalog; ++i) {
    if (str_eq(key, ascii(catalog[i].key))) {
      values = catalog[i].values;
      break;
    }
  }
  if (!values) {
    tsstr *message = str_concat(ascii("Invalid key : "), key);
    return message ? throw_boxed_error(RANGE_ERROR, from_str(message))
                   : TSV_EXCEPTION;
  }
  tsv result = tsllvm_rt_array_new();
  for (const char *item = values; *item; item += strlen(item) + 1)
    if (tsllvm_rt_array_append(result, from_str(ascii(item))) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  return result;
}

static tsv intl_call_supported_values(tsv self, tsv receiver, const tsv *args,
                                      uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return tsllvm_rt_intl_supported_values(tsllvm_rt_arg(args, count, 0));
}

tsv tsllvm_rt_intl_supported_values_value(void) {
  tsv *slot = &REALM_STATE(intl_supported_values_function);
  if (!*slot)
    *slot = native(intl_call_supported_values, "supportedValuesOf", 1);
  return *slot;
}
