// Included after UTF-16 code point traversal.

static tsv string_well_formed(tsv self, tsv receiver, bool repair) {
  tsstr *source = string_receiver(self, receiver);
  if (!source)
    return TSV_EXCEPTION;
  tsstr *output = NULL;
  for (uint32_t position = 0; position < source->len;) {
    uint32_t index = position;
    if (!is_utf16_surrogate(string_code_point(source, &position)))
      continue;
    if (!repair)
      return TSV_FALSE;
    if (!output) {
      output = str_alloc(source->len);
      memcpy(output->units, source->units, source->len * sizeof(uint16_t));
    }
    output->units[index] = 0xfffd;
  }
  return repair ? from_str(output ? output : source) : TSV_TRUE;
}

static tsv string_is_well_formed(tsv self, tsv receiver, const tsv *args,
                                 uint64_t count, NATIVE_NEW_TARGET) {
  (void)args;
  (void)count;
  return string_well_formed(self, receiver, false);
}

static tsv string_to_well_formed(tsv self, tsv receiver, const tsv *args,
                                 uint64_t count, NATIVE_NEW_TARGET) {
  (void)args;
  (void)count;
  return string_well_formed(self, receiver, true);
}
