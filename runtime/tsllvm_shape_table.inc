// The low bits select a slot. Reuse advances the high bits so an old
// inline-cache guard can never match a different descriptor.
enum {
  SHAPE_GENERATION = 1U << 22,
  SHAPE_SLOT_MASK = SHAPE_GENERATION - 1,
  SHAPE_MAX_SLOTS = SHAPE_SLOT_MASK - 1,
};

typedef union {
  tsshape *shape;
  struct {
    uint32_t next, previous_id;
  } free;
} tsshape_slot;

static tsshape empty_shape;
static tsshape_slot *shapes;
static uint32_t shape_count, shape_capacity, free_shape_slot;

static uint32_t shape_slot(uint32_t id) { return id & SHAPE_SLOT_MASK; }

static uint32_t claim_shape_id(void) {
  if (free_shape_slot) {
    tsshape_slot *slot = &shapes[free_shape_slot - 1];
    free_shape_slot = slot->free.next;
    return slot->free.previous_id + SHAPE_GENERATION;
  }
  if (shape_count == SHAPE_MAX_SLOTS)
    return 0;
  if (shape_count == shape_capacity) {
    uint32_t capacity = shape_capacity ? shape_capacity * 2 : 64;
    if (capacity > SHAPE_MAX_SLOTS)
      capacity = SHAPE_MAX_SLOTS;
    tsshape_slot *entries =
        heap_alloc_layout(capacity * sizeof *entries, HEAP_LEAF);
    if (shape_count)
      memcpy(entries, shapes, shape_count * sizeof *entries);
    shapes = entries;
    shape_capacity = capacity;
  }
  return ++shape_count;
}

static void release_shape_id(uint32_t id) {
  uint32_t index = shape_slot(id);
  tsshape_slot *slot = &shapes[index - 1];
  if (id > UINT32_MAX - SHAPE_GENERATION) {
    slot->shape = NULL;
    return;
  }
  *slot = (tsshape_slot){.free = {free_shape_slot, id}};
  free_shape_slot = index;
}
