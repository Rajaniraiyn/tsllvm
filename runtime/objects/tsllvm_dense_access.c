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

static void dense_replace(tsarray *array, uint32_t index, tsv data) {
  // Only default own data descriptors live in dense storage. Updating an
  // existing element preserves its descriptor and length, even on an array
  // whose length is read-only.
  tselementrep rep = dense_write_rep(array->rep, data);
  if (rep != array->rep)
    dense_resize(array, rep, array->capacity);
  dense_write(array, index, data);
}

tsv tsllvm_rt_object_set_number_key(tsv receiver, tsv key, tsv data,
                                    uint64_t strict) {
  uint32_t index;
  tsarray *array = own_dense_access(receiver, key, &index);
  if (!array)
    return tsllvm_rt_object_set(receiver, key, data, strict);
  dense_replace(array, index, data);
  return data;
}

static inline tsarray *own_dense_i32_access(tsv receiver, int32_t index) {
  if (index < 0 || !is_array(receiver))
    return NULL;
  tsarray *array = (tsarray *)as_object(receiver);
  return !array->sparse && dense_has(array, (uint32_t)index) ? array : NULL;
}

tsv tsllvm_rt_object_get_i32_key(tsv receiver, int32_t key, uint64_t *cache) {
  tsarray *array = own_dense_i32_access(receiver, key);
  return array ? dense_get(array, key)
               : tsllvm_rt_object_get(receiver, from_d(key), cache);
}

tsv tsllvm_rt_object_set_i32_key(tsv receiver, int32_t key, tsv data,
                                 uint64_t strict) {
  tsarray *array = own_dense_i32_access(receiver, key);
  if (!array)
    return tsllvm_rt_object_set(receiver, from_d(key), data, strict);
  dense_replace(array, key, data);
  return data;
}
