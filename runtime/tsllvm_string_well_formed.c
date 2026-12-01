// UTF-16 lone-surrogate detection and repair.

// The search starts at a code point boundary.
static uint32_t string_find_lone_surrogate(const tsstr *source,
                                           uint32_t position) {
  for (; position < source->len; ++position) {
    uint16_t first = source->units[position];
    if (!is_utf16_surrogate(first))
      continue;
    if (first >= 0xdc00 || position + 1 == source->len)
      return position;
    uint16_t second = source->units[position + 1];
    if (second < 0xdc00 || second > 0xdfff)
      return position;
    ++position;
  }
  return source->len;
}

static tsstr *string_repair_surrogates(tsstr *source) {
  uint32_t index = string_find_lone_surrogate(source, 0);
  if (index == source->len)
    return source;
  tsstr *output = str_alloc(source->len);
  memcpy(output->units, source->units, source->len * sizeof(uint16_t));
  do {
    output->units[index] = 0xfffd;
    index = string_find_lone_surrogate(source, index + 1);
  } while (index < source->len);
  return output;
}

static tsv string_is_well_formed(tsv self, tsv receiver, const tsv *args,
                                 uint64_t count, NATIVE_NEW_TARGET) {
  (void)args;
  (void)count;
  tsstr *source = string_receiver(self, receiver);
  return source
             ? from_bool(string_find_lone_surrogate(source, 0) == source->len)
             : TSV_EXCEPTION;
}

static tsv string_to_well_formed(tsv self, tsv receiver, const tsv *args,
                                 uint64_t count, NATIVE_NEW_TARGET) {
  (void)args;
  (void)count;
  tsstr *source = string_receiver(self, receiver);
  return source ? from_str(string_repair_surrogates(source)) : TSV_EXCEPTION;
}
