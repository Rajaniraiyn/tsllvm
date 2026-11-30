// Each cache belongs to one constant string key and one access operation.
// A shape guard therefore suffices to recover its named own slot.
static inline tsobject *literal_cache_object(tsv receiver) {
  if (!is_plain_object(receiver))
    return NULL;
  tsobject *obj = as_object(receiver);
  return obj->header.kind == TSV_HEAP_OBJECT &&
                 !obj->properties.module_namespace
             ? obj
             : NULL;
}

static inline const tsproperty *literal_cache_field(const tsobject *obj,
                                                    uint64_t plan) {
  if (!obj || !plan || obj->header.shape_id != plan >> 32)
    return NULL;
  return &fields_of(obj)[(uint32_t)plan];
}

static inline const tsproperty *hinted_own_field(const tsobject *obj, tsv key,
                                                 uint64_t slot) {
  if (!obj || obj->header.shape_id == DICTIONARY_SHAPE || !is_str(key))
    return NULL;
  const tsshape *shape = shape_of(obj);
  if (slot >= shape->count || !str_eq(shape->fields[slot].key, as_str(key)))
    return NULL;
  return &shape->fields[slot];
}

static inline tsv get_literal(tsv receiver, tsv key, uint64_t *cache,
                              uint64_t prediction) {
  tsobject *obj = literal_cache_object(receiver);
  uint64_t plan = *cache;
  const tsproperty *field = literal_cache_field(obj, plan);
  if (field && !(field->flags & RAW_PROPERTY))
    return decode_field(field->field, obj->properties.slots[(uint32_t)plan]);
  if (prediction != UINT64_MAX) {
    field = hinted_own_field(obj, key, prediction);
    if (field && !(field->flags & RAW_PROPERTY)) {
      *cache = (uint64_t)obj->header.shape_id << 32 | prediction;
      return decode_field(field->field, obj->properties.slots[prediction]);
    }
  }
  return tsllvm_rt_object_get(receiver, key, cache);
}

tsv tsllvm_rt_object_get_literal(tsv receiver, tsv key, uint64_t *cache) {
  return get_literal(receiver, key, cache, UINT64_MAX);
}

tsv tsllvm_rt_object_get_hinted(tsv receiver, tsv key, uint64_t *cache,
                                uint64_t slot) {
  return get_literal(receiver, key, cache, slot);
}

static RT_COLD tsv set_literal_miss(tsv receiver, tsv key, tsv data,
                                    uint64_t strict, uint64_t *cache) {
  tsv result = tsllvm_rt_object_set(receiver, key, data, strict);
  if (result != TSV_EXCEPTION) {
    tsobject *obj = literal_cache_object(receiver);
    if (obj && obj->header.shape_id != DICTIONARY_SHAPE &&
        !obj->properties.watchpoints) {
      uint32_t slot = own_index(obj, as_str(key));
      if (slot != UINT32_MAX)
        *cache = (uint64_t)obj->header.shape_id << 32 | slot;
    }
  }
  return result;
}

static bool literal_field_accepts(tsfield field, tsv value) {
  switch (field) {
  case FIELD_I32:
    return field_for(value) == FIELD_I32;
  case FIELD_F64:
    return is_num(value);
  case FIELD_ACYCLIC:
    return is_str(value);
  case FIELD_HEAP:
    return is_str(value) || is_object(value);
  case FIELD_TAGGED:
    return true;
  }
  return false;
}

tsv tsllvm_rt_object_set_literal(tsv receiver, tsv key, tsv data,
                                 uint64_t strict, uint64_t *cache) {
  tsobject *obj = literal_cache_object(receiver);
  uint64_t plan = *cache;
  const tsproperty *field = literal_cache_field(obj, plan);
  if (field && (field->flags & (WRITABLE | RAW_PROPERTY)) == WRITABLE &&
      !obj->properties.watchpoints &&
      literal_field_accepts(field->field, data)) {
    obj->properties.slots[(uint32_t)plan] = encode_field(field->field, data);
    return data;
  }
  return set_literal_miss(receiver, key, data, strict, cache);
}
