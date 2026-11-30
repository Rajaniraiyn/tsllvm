// Included by tsllvm_rt.c after the realm and object descriptor helpers.
tsv tsllvm_rt_stable_own_data(tsv receiver, tsv key) {
  // Global declarations have a separate storage contract.
  if (receiver == realm_global || !is_plain_object(receiver) || !is_str(key))
    return TSV_HOLE;
  tsobject *obj = as_object(receiver);
  if (obj->header.kind != TSV_HEAP_OBJECT || obj->properties.module_namespace ||
      obj->properties.arguments || !obj->properties.nonextensible)
    return TSV_HOLE;
  uint32_t slot = own_index(obj, as_str(key));
  if (slot == UINT32_MAX)
    return TSV_HOLE;
  const tsproperty *field = &fields_of(obj)[slot];
  if (field->flags & (CONFIGURABLE | WRITABLE | RAW_PROPERTY))
    return TSV_HOLE;
  // An ordinary own data property with both descriptor bits cleared can
  // only be redefined to SameValue. The snapshot survives reentry and
  // storage movement. An absent, writable, or configurable property never
  // grants that proof, even when the receiver is nonextensible.
  return decode_field(field->field, obj->properties.slots[slot]);
}
