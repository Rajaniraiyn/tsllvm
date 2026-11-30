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

tsv tsllvm_rt_object_get_literal(tsv receiver, tsv key, uint64_t *cache) {
  tsobject *obj = literal_cache_object(receiver);
  uint64_t plan = *cache;
  const tsproperty *field = literal_cache_field(obj, plan);
  if (field && !(field->flags & RAW_PROPERTY))
    return decode_field(field->field, obj->properties.slots[(uint32_t)plan]);
  return tsllvm_rt_object_get(receiver, key, cache);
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

tsv tsllvm_rt_object_set_literal(tsv receiver, tsv key, tsv data,
                                 uint64_t strict, uint64_t *cache) {
  tsobject *obj = literal_cache_object(receiver);
  uint64_t plan = *cache;
  const tsproperty *field = literal_cache_field(obj, plan);
  if (field && (field->flags & (WRITABLE | RAW_PROPERTY)) == WRITABLE &&
      !obj->properties.watchpoints &&
      (field->field == FIELD_TAGGED ||
       widen(field->field, field_for(data)) == field->field)) {
    obj->properties.slots[(uint32_t)plan] = encode_field(field->field, data);
    return data;
  }
  return set_literal_miss(receiver, key, data, strict, cache);
}
