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

// OrdinarySet of a missing element walks the prototype chain for a setter,
// a read-only element or an exotic object before it adds an own property.
// An array whose prototype is this realm's Array.prototype skips the walk
// while neither Array.prototype nor Object.prototype has an indexed property
// and neither prototype link has changed. Array.prototype's own elements are
// checked directly. A watchpoint on both objects covers named index keys and
// prototype changes; once broken it stays broken.
static RT_COLD bool arm_array_prototypes_index_free(tsarray *prototype) {
  tswatchpoint *point = &array_prototypes_index_free;
  tsv parent = prototype->object.properties.prototype;
  if (point->indices || !is_object(parent))
    return false;
  tsobject *object = as_object(parent);
  if (object->header.kind != TSV_HEAP_OBJECT ||
      object->properties.prototype != TSV_NULL)
    return false;
  const tsproperty *fields = fields_of(object);
  for (uint32_t i = 0; i < object->properties.count; i++)
    if (array_index(fields[i].key) != UINT32_MAX)
      return false;
  *point = (tswatchpoint){.valid = true, .indices = true};
  link_watchpoint(object, point, &point->first);
  tswatchlink *link = heap_alloc_layout(sizeof *link, HEAP_WATCH_LINK);
  link_watchpoint(&prototype->object, point, link);
  return true;
}

static inline tsarray *new_element_access(tsv receiver, uint32_t index) {
  if (!is_array(receiver) || index == UINT32_MAX)
    return NULL;
  tsarray *array = (tsarray *)as_object(receiver);
  if (array->sparse || array->object.properties.nonextensible ||
      (index >= array->length && array->length_readonly) ||
      array->object.properties.prototype != array_prototype)
    return NULL;
  tsarray *prototype = (tsarray *)as_object(array_prototype);
  if (prototype->sparse || prototype->extent)
    return NULL;
  if (!array_prototypes_index_free.valid &&
      !arm_array_prototypes_index_free(prototype))
    return NULL;
  return array;
}

static tsarray *number_key_element(tsv receiver, tsv key, uint32_t *index) {
  if (!is_array(receiver) || !is_num(key))
    return NULL;
  double numeric = to_d(key);
  if (!(numeric >= 0 && numeric < UINT32_MAX))
    return NULL;
  *index = (uint32_t)numeric;
  return numeric == *index ? new_element_access(receiver, *index) : NULL;
}

// Returns TSV_HOLE when neither element path applies.
static tsv object_set_number_key(tsv receiver, tsv key, tsv data) {
  uint32_t index;
  tsarray *array = own_dense_access(receiver, key, &index);
  if (array) {
    dense_replace(array, index, data);
    return data;
  }
  array = number_key_element(receiver, key, &index);
  if (!array)
    return TSV_HOLE;
  element_define(array, NULL, index, data);
  return data;
}

tsv tsllvm_rt_object_set_number_key(tsv receiver, tsv key, tsv data,
                                    uint64_t strict) {
  tsv result = object_set_number_key(receiver, key, data);
  return result != TSV_HOLE ? result
                            : object_set_generic(receiver, key, data, strict);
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
  if (array) {
    dense_replace(array, key, data);
    return data;
  }
  array = key < 0 ? NULL : new_element_access(receiver, (uint32_t)key);
  if (!array)
    return object_set_generic(receiver, from_d(key), data, strict);
  element_define(array, NULL, (uint32_t)key, data);
  return data;
}
