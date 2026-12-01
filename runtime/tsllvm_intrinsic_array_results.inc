// Built-ins that return ordinary Array exotic objects from the array runtime.

typedef enum { OWN_KEYS, OWN_VALUES, OWN_ENTRIES } enumeration_mode;

static tsv enumerate_own(tsv value, enumeration_mode mode) {
  value = to_object(value);
  if (value == TSV_EXCEPTION)
    return value;

  bool keys_only = mode == OWN_KEYS;
  // With no getter or trap to run, enumerability comes from the key snapshot.
  bool keys_filtered = keys_only && !proxy_kind(as_object(value)->header.kind);
  tskeylist list;
  if (!(keys_filtered ? enumerable_string_keys(value, &list)
                      : own_property_keys(value, &list)))
    return TSV_EXCEPTION;
  tsv result = tsllvm_rt_array_new();
  for (uint32_t i = 0; i < list.count; i++) {
    tsstr *key = list.keys[i].key;
    if (!keys_filtered) {
      if (symbol_key(key))
        continue;
      // An earlier getter or proxy trap may have changed this descriptor.
      unsigned flags;
      tsv found = own_descriptor(value, key, &flags, NULL);
      if (found == TSV_EXCEPTION) {
        result = found;
        break;
      }
      if (found == TSV_FALSE || !(flags & ENUMERABLE))
        continue;
    }
    tsv entry = from_str(key);
    if (!keys_only) {
      tsv data = get_property(value, key);
      if (data == TSV_EXCEPTION) {
        result = data;
        break;
      }
      if (mode == OWN_ENTRIES) {
        entry = tsllvm_rt_array_new();
        tsllvm_rt_array_append(entry, from_str(key));
        tsllvm_rt_array_append(entry, data);
      } else {
        entry = data;
      }
    }
    if (tsllvm_rt_array_append(result, entry) == TSV_EXCEPTION) {
      result = TSV_EXCEPTION;
      break;
    }
  }
  free(list.keys);
  return result;
}

#define ENUMERATION_METHOD(name, mode)                                         \
  static tsv object_##name(tsv self, tsv receiver, const tsv *args,            \
                           uint64_t count, NATIVE_NEW_TARGET) {                \
    (void)self;                                                                \
    (void)receiver;                                                            \
    return enumerate_own(tsllvm_rt_arg(args, count, 0), mode);                 \
  }
ENUMERATION_METHOD(keys, OWN_KEYS)
ENUMERATION_METHOD(values, OWN_VALUES)
ENUMERATION_METHOD(entries, OWN_ENTRIES)
#undef ENUMERATION_METHOD

static tsv own_key_array(tsv value, bool symbols) {
  value = to_object(value);
  if (value == TSV_EXCEPTION)
    return value;
  tskeylist list;
  if (symbols && !proxy_kind(as_object(value)->header.kind)) {
    // Virtual element keys are all strings. Proxy traps still report their
    // complete key list so the runtime can check their invariants.
    list.keys =
        ordered_keys_limited(object_storage(value), false, &list.count, 0);
  } else if (!own_property_keys(value, &list)) {
    return TSV_EXCEPTION;
  }
  tsv result = tsllvm_rt_array_new();
  for (uint32_t i = 0; i < list.count; ++i) {
    tsstr *key = list.keys[i].key;
    if (symbol_key(key) == symbols)
      tsllvm_rt_array_append(result, from_key(key));
  }
  free(list.keys);
  return result;
}

static tsv object_property_names(tsv self, tsv receiver, const tsv *args,
                                 uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return own_key_array(tsllvm_rt_arg(args, count, 0), false);
}

static tsv object_property_symbols(tsv self, tsv receiver, const tsv *args,
                                   uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return own_key_array(tsllvm_rt_arg(args, count, 0), true);
}

static tsv string_split(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        NATIVE_NEW_TARGET) {
  if (nullish(receiver)) {
    string_receiver(self, receiver);
    return TSV_EXCEPTION;
  }
  tsv separator = tsllvm_rt_arg(args, n, 0);
  tsv limit = tsllvm_rt_arg(args, n, 1);
  tsv method = string_symbol_method(separator, well_known_split(), false);
  if (method == TSV_EXCEPTION)
    return method;
  if (method != TSV_UNDEFINED) {
    tsv arguments[] = {receiver, limit};
    return enter_callable(method, separator, arguments, 2,
                                     TSV_UNDEFINED);
  }

  tsstr *text = to_string(receiver);
  if (!text)
    return TSV_EXCEPTION;
  uint32_t maximum = UINT32_MAX;
  if (limit != TSV_UNDEFINED) {
    double numeric;
    if (!numeric_value(limit, &numeric))
      return TSV_EXCEPTION;
    maximum = (uint32_t)to_int32(numeric);
  }
  tsstr *needle = to_string(separator);
  if (!needle)
    return TSV_EXCEPTION;
  tsv result = tsllvm_rt_array_new();
  if (!maximum)
    return result;
  if (separator == TSV_UNDEFINED)
    return tsllvm_rt_array_append(result, from_str(text));
  if (!needle->len) {
    uint32_t count = text->len < maximum ? text->len : maximum;
    for (uint32_t i = 0; i < count; i++)
      if (tsllvm_rt_array_append(
              result, from_str(string_slice(text, i, i + 1))) == TSV_EXCEPTION)
        return TSV_EXCEPTION;
    return result;
  }
  uint32_t start = 0, position = 0, count = 0;
  while (position < text->len && needle->len <= text->len - position) {
    if (!units_at(text, needle, position)) {
      position++;
      continue;
    }
    tsv piece = from_str(string_slice(text, start, position));
    if (tsllvm_rt_array_append(result, piece) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    if (++count == maximum)
      return result;
    position += needle->len;
    start = position;
  }
  return tsllvm_rt_array_append(result,
                                from_str(string_slice(text, start, text->len)));
}
