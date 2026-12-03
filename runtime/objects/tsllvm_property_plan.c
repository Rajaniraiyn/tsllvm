// A shaped own-property cache fits the complete access plan in one word.
// Shapes are immutable and dictionary entries never seed a plan.
#define PROPERTY_PLAN_SLOT_MASK UINT64_C(0xff)
#define PROPERTY_PLAN_FIELD_SHIFT 8
#define PROPERTY_PLAN_FLAGS_SHIFT 16
#define PROPERTY_PLAN_DEPTH_SHIFT 24
#define PROPERTY_PLAN_SHAPE_SHIFT 32

_Static_assert(SHAPE_LIMIT <= PROPERTY_PLAN_SLOT_MASK + 1,
               "shaped slot must fit the property plan");

static inline uint64_t property_plan(const tsobject *obj, uint32_t slot) {
  const tsproperty *field = &fields_of(obj)[slot];
  return ((uint64_t)obj->header.shape_id << PROPERTY_PLAN_SHAPE_SHIFT) |
         ((uint64_t)field->flags << PROPERTY_PLAN_FLAGS_SHIFT) |
         ((uint64_t)field->field << PROPERTY_PLAN_FIELD_SHIFT) | slot;
}

static inline bool property_plan_matches(const tsobject *obj, uint64_t plan) {
  return obj && plan &&
         obj->header.shape_id == plan >> PROPERTY_PLAN_SHAPE_SHIFT;
}

static inline uint32_t property_plan_slot(uint64_t plan) {
  return plan & PROPERTY_PLAN_SLOT_MASK;
}

static inline tsfield property_plan_field(uint64_t plan) {
  return (uint8_t)(plan >> PROPERTY_PLAN_FIELD_SHIFT);
}

static inline uint8_t property_plan_flags(uint64_t plan) {
  return (uint8_t)(plan >> PROPERTY_PLAN_FLAGS_SHIFT);
}

static inline tsobject *literal_cache_object(tsv receiver) {
#if TSV_USE_JSC
  if (!is_heap_kind(receiver, TSV_HEAP_OBJECT))
    return NULL;
#else
  if (!is_plain_object(receiver) ||
      as_object(receiver)->header.kind != TSV_HEAP_OBJECT)
    return NULL;
#endif
  tsobject *obj = as_object(receiver);
  return obj->properties.module_namespace ? NULL : obj;
}

typedef struct {
  const uint64_t *atom;
  tsliteral_read_entry entry;
} tsshared_read_entry;

// Saturated sites share a bounded table keyed by the literal's static storage
// and the receiver shape. The entry still checks the complete cached chain.
static tsshared_read_entry shared_read_entries[64];

static tsshared_read_entry *shared_read_entry(const uint64_t *atom,
                                              uint32_t shape) {
  uintptr_t hash = ((uintptr_t)atom >> 3) ^ (shape * UINT32_C(0x9e3779b9));
  return &shared_read_entries[hash % (sizeof shared_read_entries /
                                      sizeof shared_read_entries[0])];
}

static void record_literal_property(tsliteral_read_cache *cache, tsobject *obj,
                                    tsobject *holder, uint64_t slot,
                                    const uint64_t *atom) {
  if (slot >= SHAPE_LIMIT || holder->header.shape_id == DICTIONARY_SHAPE)
    return;
  uint64_t plan = property_plan(holder, slot);
  if (property_plan_flags(plan) & RAW_PROPERTY)
    return;
  if (holder == obj && !cache->own) {
    cache->own = plan;
    return;
  }

  // A plan checks each current ancestor's shape and reads the current holder.
  // Objects with the same shape can have different prototypes and slot values.
  uint32_t receiver_shape = obj->header.shape_id;
  uint64_t shapes = 0;
  unsigned depth = 0;
  for (; obj != holder; ++depth) {
    if (depth == 2 || obj->header.shape_id == DICTIONARY_SHAPE)
      return;
    shapes |= (uint64_t)obj->header.shape_id << (32 * depth);
    obj = literal_cache_object(obj->properties.prototype);
    if (!obj)
      return;
  }
  plan |= (uint64_t)depth << PROPERTY_PLAN_DEPTH_SHIFT;
  for (size_t i = 0; i < TSLLVM_LITERAL_READ_ADDITIONAL; ++i) {
    tsliteral_read_entry *entry = &cache->additional[i];
    if (entry->plan == plan && entry->shapes == shapes)
      return;
    if (!entry->plan) {
      *entry = (tsliteral_read_entry){plan, shapes};
      return;
    }
  }
  *shared_read_entry(atom, receiver_shape) =
      (tsshared_read_entry){atom, {plan, shapes}};
}
