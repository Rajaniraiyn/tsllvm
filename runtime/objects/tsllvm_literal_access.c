static inline const tsproperty *hinted_own_field(const tsobject *obj, tsv key,
                                                 uint64_t slot) {
  if (!obj || obj->header.shape_id == DICTIONARY_SHAPE || !is_str(key))
    return NULL;
  const tsshape *shape = shape_of(obj);
  if (slot >= shape->count || !str_eq(shape->fields[slot].key, as_str(key)))
    return NULL;
  return &shape->fields[slot];
}

static inline const tsobject *literal_holder(const tsobject *obj,
                                             tsliteral_read_entry entry) {
  uint8_t depth = entry.plan >> PROPERTY_PLAN_DEPTH_SHIFT;
  uint64_t shapes = entry.shapes;
  for (uint8_t i = 0; i < depth; ++i) {
    if (obj->header.shape_id != (uint32_t)shapes)
      return NULL;
    obj = literal_cache_object(obj->properties.prototype);
    if (!obj)
      return NULL;
    shapes >>= 32;
  }
  return property_plan_matches(obj, entry.plan) ? obj : NULL;
}

static inline tsv read_literal_slot(const tsobject *holder, uint64_t plan) {
  return decode_field(property_plan_field(plan),
                      holder->properties.slots[property_plan_slot(plan)]);
}

static RT_COLD_PATH tsv get_literal_miss(tsv receiver, tsv key,
                                         tsliteral_read_cache *cache,
                                         const uint64_t *atom, bool ordinary) {
  if (!ordinary)
    return tsllvm_rt_object_get(receiver, key, &cache->generic);
  if (cache->additional[TSLLVM_LITERAL_READ_ADDITIONAL - 1].plan) {
    const tsobject *obj = as_object(receiver);
    tsshared_read_entry entry = *shared_read_entry(atom, obj->header.shape_id);
    if (entry.atom == atom) {
      const tsobject *holder = literal_holder(obj, entry.entry);
      if (holder)
        return read_literal_slot(holder, entry.entry.plan);
    }
  }
  return get_property_with_plan(receiver, as_str(key), receiver, NULL, false,
                                NULL, cache, atom);
}

// Everything after the own-plan check: prototype and polymorphic plans, the
// slot prediction and the generic lookup. Out of line, so the entry below is
// small enough for LLVM to inline at every literal read.
static __attribute__((noinline)) tsv
get_literal_slow(tsobject *obj, tsv receiver, tsv key,
                 tsliteral_read_cache *cache, const uint64_t *atom) {
  for (size_t i = 0; i < TSLLVM_LITERAL_READ_ADDITIONAL; ++i) {
    tsliteral_read_entry entry = cache->additional[i];
    if (!entry.plan)
      break;
    const tsobject *holder = literal_holder(obj, entry);
    if (holder)
      return read_literal_slot(holder, entry.plan);
  }
  return get_literal_miss(receiver, key, cache, atom, true);
}

// One entry for every literal-key read. `prediction` is a TypeScript slot
// hint or UINT64_MAX, a constant at each call site. The hint is tried on an
// own-cache miss before the out-of-line rest: a polymorphic read then costs a
// field-key compare instead of a call. An own data property shadows any
// prototype entry, so trying it first does not change the result. When no
// site passes a hint, IPSCCP folds the check away and the type-erased program
// runs the same code as before (principle 6). A second entry for hinted reads
// used to share one copy of the whole lookup with the generic reads and slowed
// Octane Richards by about 8%.
tsv tsllvm_rt_object_get_literal(tsv receiver, tsv key,
                                 tsliteral_read_cache *cache,
                                 const uint64_t *atom, uint64_t prediction) {
  tsobject *obj = literal_cache_object(receiver);
  if (!obj)
    return get_literal_miss(receiver, key, cache, atom, false);
  uint64_t plan = cache->own;
  if (__builtin_expect_with_probability(property_plan_matches(obj, plan), 1,
                                        2000.0 / 2001.0))
    return read_literal_slot(obj, plan);
  if (prediction != UINT64_MAX) {
    const tsproperty *field = hinted_own_field(obj, key, prediction);
    if (field && !(field->flags & RAW_PROPERTY)) {
      record_literal_property(cache, obj, obj, prediction, atom);
      return decode_field(field->field, obj->properties.slots[prediction]);
    }
  }
  return get_literal_slow(obj, receiver, key, cache, atom);
}

static RT_COLD_PATH tsv set_literal_miss(tsv receiver, tsv key, tsv data,
                                         uint64_t strict, uint64_t *cache) {
  tsv result = tsllvm_rt_object_set(receiver, key, data, strict);
  if (result != TSV_EXCEPTION) {
    tsobject *obj = literal_cache_object(receiver);
    if (obj && obj->header.shape_id != DICTIONARY_SHAPE &&
        !obj->properties.watchpoints) {
      uint32_t slot = own_index(obj, as_str(key));
      if (slot != UINT32_MAX)
        *cache = property_plan(obj, slot);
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
  if (__builtin_expect_with_probability(
          property_plan_matches(obj, plan) &&
              (property_plan_flags(plan) & (WRITABLE | RAW_PROPERTY)) ==
                  WRITABLE &&
              !obj->properties.watchpoints &&
              literal_field_accepts(property_plan_field(plan), data),
          1, 2000.0 / 2001.0)) {
    obj->properties.slots[property_plan_slot(plan)] =
        encode_field(property_plan_field(plan), data);
    return data;
  }
  return set_literal_miss(receiver, key, data, strict, cache);
}
