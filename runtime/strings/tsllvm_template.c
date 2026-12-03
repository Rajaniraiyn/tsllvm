// Included after the ordinary object and array operations.

static tsv template_object(const tsv *args, uint64_t count) {
  if (count < 3 || !(count & 1) || !is_str(args[0]))
    abort();
  tsv *map = &REALM_STATE(template_map);
  if (!*map)
    *map = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsstr *key = as_str(args[0]);
  tsv existing = get_property(*map, key);
  if (existing != TSV_UNDEFINED)
    return existing;

  tsv cooked = tsllvm_rt_array_new();
  tsv raw = tsllvm_rt_array_new();
  for (uint64_t i = 1; i < count; i += 2) {
    if (tsllvm_rt_array_append(cooked, args[i]) == TSV_EXCEPTION ||
        tsllvm_rt_array_append(raw, args[i + 1]) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
  if (set_integrity(raw, true) == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  define(as_object(cooked), ascii("raw"), raw, 0);
  if (set_integrity(cooked, true) == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  define(as_object(*map), key, cooked, 0);
  return cooked;
}
