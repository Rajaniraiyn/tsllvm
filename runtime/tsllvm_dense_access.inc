// Positive hits use the same dense elements and representations as descriptor
// lookup. Holes, changed descriptors and other receiver kinds use full lookup.
static inline tsarray *own_dense_access(tsv receiver, tsv key,
                                        uint32_t *index) {
  if (!is_array(receiver) || !is_num(key))
    return NULL;
  tsarray *array = (tsarray *)as_object(receiver);
  double numeric = to_d(key);
  // The cast is in range and treats -0 as index zero. 2^32 - 1 is a
  // named property even on arrays.
  if (array->sparse || !(numeric >= 0 && numeric < array->extent))
    return NULL;
  uint32_t candidate = (uint32_t)numeric;
  if (numeric != candidate || !dense_has(array, candidate))
    return NULL;
  *index = candidate;
  return array;
}

tsv tsllvm_rt_object_get_number_key(tsv receiver, tsv key, uint64_t *cache) {
  uint32_t index;
  tsarray *array = own_dense_access(receiver, key, &index);
  return array ? dense_get(array, index)
               : tsllvm_rt_object_get(receiver, key, cache);
}

tsv tsllvm_rt_object_set_number_key(tsv receiver, tsv key, tsv data,
                                    uint64_t strict) {
  uint32_t index;
  tsarray *array = own_dense_access(receiver, key, &index);
  if (!array)
    return tsllvm_rt_object_set(receiver, key, data, strict);
  // Only default own data descriptors live in dense storage. Updating an
  // existing element preserves its descriptor and length, even on an array
  // whose length is read-only.
  tselementrep rep = dense_write_rep(array->rep, data);
  if (rep != array->rep)
    dense_resize(array, rep, array->capacity);
  dense_write(array, index, data);
  return data;
}
