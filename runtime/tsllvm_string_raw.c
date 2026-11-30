// Included with the native String operations.

static bool append_raw_piece(tsstr **result, tsv piece) {
  if (piece == TSV_EXCEPTION)
    return false;
  tsstr *string = to_string(piece);
  if (!string)
    return false;
  *result = str_concat(*result, string);
  return *result != NULL;
}

static tsv string_raw(tsv self, tsv receiver, const tsv *args, uint64_t count,
                      NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv template = to_object(tsllvm_rt_arg(args, count, 0));
  if (template == TSV_EXCEPTION)
    return template;
  tsv raw = get_property(template, ascii("raw"));
  if (raw == TSV_EXCEPTION)
    return raw;
  // String length and in-range indices are own data on the transient wrapper.
  if (!is_str(raw))
    raw = to_object(raw);
  uint64_t length;
  if (raw == TSV_EXCEPTION || !array_length_of(raw, &length, NULL))
    return TSV_EXCEPTION;

  tsstr *result = empty_string();
  for (uint64_t i = 0; i < length; i++) {
    if (!append_raw_piece(&result, indexed_get(raw, i, false)))
      return TSV_EXCEPTION;
    if (i + 1 < length && i + 1 < count &&
        !append_raw_piece(&result, args[i + 1]))
      return TSV_EXCEPTION;
  }
  return from_str(result);
}
