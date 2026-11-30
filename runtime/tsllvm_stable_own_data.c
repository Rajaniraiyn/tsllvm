// Included by tsllvm_rt.c after the realm and object descriptor helpers.
static inline tsv stable_own_data(tsv receiver, tsv key, uint64_t prediction) {
  // Global declarations have a separate storage contract.
  if (receiver == realm_global || !is_str(key))
    return TSV_HOLE;
  tsobject *obj = literal_cache_object(receiver);
  if (!obj || obj->properties.arguments || !obj->properties.nonextensible)
    return TSV_HOLE;
  uint64_t slot = prediction;
  const tsproperty *field;
  if (prediction == UINT64_MAX) {
    slot = own_index(obj, as_str(key));
    if (slot == UINT32_MAX)
      return TSV_HOLE;
    field = &fields_of(obj)[slot];
  } else {
    field = hinted_own_field(obj, key, slot);
  }
  if (!field || (field->flags & (CONFIGURABLE | WRITABLE | RAW_PROPERTY)))
    return TSV_HOLE;
  // An ordinary own data property with both descriptor bits cleared can
  // only be redefined to SameValue. The snapshot survives reentry and
  // storage movement.
  return decode_field(field->field, obj->properties.slots[slot]);
}

tsv tsllvm_rt_stable_own_data(tsv receiver, tsv key) {
  return stable_own_data(receiver, key, UINT64_MAX);
}

tsv tsllvm_rt_stable_own_data_hinted(tsv receiver, tsv key, uint64_t slot) {
  return stable_own_data(receiver, key, slot);
}
