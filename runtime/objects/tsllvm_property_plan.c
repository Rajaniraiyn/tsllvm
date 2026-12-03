// A shaped own-property cache fits the complete access plan in one word.
// Shapes are immutable and dictionary entries never seed a plan.
#define PROPERTY_PLAN_SLOT_MASK UINT64_C(0xff)
#define PROPERTY_PLAN_FIELD_SHIFT 8
#define PROPERTY_PLAN_FLAGS_SHIFT 16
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
