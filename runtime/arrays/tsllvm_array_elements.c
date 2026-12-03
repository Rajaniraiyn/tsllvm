// Array payload and indexed storage. Included after ordinary descriptor
// storage.
typedef enum {
  ELEMENT_I32,
  ELEMENT_F64,
  ELEMENT_TAGGED,
} tselementrep;

typedef struct {
  tsobject object;
  uint32_t length, capacity, extent;
  uint8_t rep;
  bool sparse;
  bool length_readonly;
  uint64_t *present; // Allocated only after a hole appears in dense storage.
  int32_t *elements_i32 RT_COUNTED_BY_OR_NULL(capacity);
  uint64_t *elements_wide RT_COUNTED_BY_OR_NULL(capacity);
} tsarray;

static bool is_array(tsv value) {
  return is_plain_object(value) &&
         as_object(value)->header.kind == TSV_HEAP_ARRAY;
}

static tsv array_new(tsv prototype, uint32_t length) {
  tsarray *array = heap_alloc_layout(sizeof *array, HEAP_ARRAY);
  *array = (tsarray){.object = {.header = {0, 0, TSV_HEAP_ARRAY},
                                .properties = {.prototype = prototype}},
                     .length = length};
  tsv value = (uintptr_t)array;
#if !TSV_USE_JSC
  value |= TSV_NANBOX_OBJECT;
#endif
  return value;
}

static uint32_t array_index(tsstr *key) {
  if (symbol_key(key) || !key->len || key->len > 10 ||
      (key->len > 1 && key->units[0] == '0'))
    return UINT32_MAX;
  uint64_t index = 0;
  for (uint32_t i = 0; i < key->len; i++) {
    if (key->units[i] < '0' || key->units[i] > '9')
      return UINT32_MAX;
    index = index * 10 + key->units[i] - '0';
  }
  return index < UINT32_MAX ? (uint32_t)index : UINT32_MAX;
}

static bool dense_has(const tsarray *array, uint32_t index) {
  return index < array->extent &&
         (!array->present || (array->present[index / 64] >> (index % 64) & 1));
}

static tsv dense_get(const tsarray *array, uint32_t index) {
  if (array->rep == ELEMENT_I32)
    return from_d(array->elements_i32[index]);
  uint64_t bits = array->elements_wide[index];
  return array->rep == ELEMENT_F64 ? decode_field(FIELD_F64, bits) : bits;
}

static void set_present(tsarray *array, uint32_t index) {
  array->present[index / 64] |= UINT64_C(1) << (index % 64);
}

static size_t array_presence_words(uint32_t count) {
  return count / 64 + (count % 64 != 0);
}

static uint64_t presence_prefix(uint32_t count) {
  return (UINT64_C(1) << (count % 64)) - 1;
}

static void dense_holes(tsarray *array) {
  if (array->present)
    return;
  size_t bytes = array_presence_words(array->capacity) * sizeof *array->present;
  size_t whole_words = array->extent / 64;
  size_t prefix_bytes = whole_words * sizeof *array->present;
  array->present = xrealloc(NULL, bytes);
  heap_charge_allocation(bytes);
  memset(array->present, 0xff, prefix_bytes);
  memset(array->present + whole_words, 0, bytes - prefix_bytes);
  if (array->extent % 64)
    array->present[whole_words] = presence_prefix(array->extent);
}

static void element_delete(tsarray *array, uint32_t index) {
  if (!dense_has(array, index))
    return;
  if (index + 1 == array->extent)
    array->extent--;
  else
    dense_holes(array);
  if (array->present)
    array->present[index / 64] &= ~(UINT64_C(1) << (index % 64));
}

static void dense_write(tsarray *array, uint32_t index, tsv value) {
  if (array->rep == ELEMENT_I32)
    array->elements_i32[index] = (int32_t)to_d(value);
  else
    array->elements_wide[index] =
        array->rep == ELEMENT_F64 ? encode_field(FIELD_F64, value) : value;
}

static void *dense_storage(const tsarray *array) {
  return array->rep == ELEMENT_I32 ? (void *)array->elements_i32
                                   : array->elements_wide;
}

// Ordinary descriptors represent indexed accessors and element attributes.
static void array_use_sparse(tsarray *array) {
  if (array->sparse)
    return;
  if (!array->object.properties.capacity)
    reserve_slots(&array->object.properties);
  use_dictionary(&array->object);
  for (uint32_t i = 0; i < array->extent; i++)
    if (dense_has(array, i))
      define(&array->object, num_to_str(i), dense_get(array, i), DATA_PROPERTY);
  free(dense_storage(array));
  free(array->present);
  array->elements_i32 = NULL;
  array->elements_wide = NULL;
  array->present = NULL;
  array->extent = array->capacity = 0;
  array->sparse = true;
}

static tselementrep dense_write_rep(tselementrep current, tsv value) {
  if (current == ELEMENT_TAGGED)
    return ELEMENT_TAGGED;
  if (current == ELEMENT_F64)
    return is_num(value) ? ELEMENT_F64 : ELEMENT_TAGGED;
  tsfield field = field_for(value);
  return field == FIELD_I32   ? ELEMENT_I32
         : field == FIELD_F64 ? ELEMENT_F64
                              : ELEMENT_TAGGED;
}

static RT_COLD void dense_widen(tsarray *array, tselementrep rep,
                                uint32_t capacity) {
  tsarray old = *array;
  array->elements_wide = xrealloc(NULL, (size_t)capacity * sizeof(uint64_t));
  array->elements_i32 = NULL;
  array->rep = rep;
  for (uint32_t i = 0; i < old.extent; i++)
    if (dense_has(&old, i))
      dense_write(array, i, dense_get(&old, i));
  free(dense_storage(&old));
}

static RT_COLD void dense_resize(tsarray *array, tselementrep rep,
                                 uint32_t capacity) {
  size_t bytes = (size_t)capacity *
                 (rep == ELEMENT_I32 ? sizeof(int32_t) : sizeof(uint64_t));
  if (rep != array->rep)
    dense_widen(array, rep, capacity);
  else if (rep == ELEMENT_I32)
    array->elements_i32 = xrealloc(array->elements_i32, bytes);
  else
    array->elements_wide = xrealloc(array->elements_wide, bytes);
  heap_charge_allocation(bytes);
  if (array->present && capacity != array->capacity) {
    size_t before = array_presence_words(array->capacity);
    size_t after = array_presence_words(capacity);
    array->present = xrealloc(array->present, after * sizeof *array->present);
    heap_charge_allocation((after - before) * sizeof *array->present);
    memset(array->present + before, 0,
           (after - before) * sizeof *array->present);
  }
  array->capacity = capacity;
}

static bool sparse_growth(const tsarray *array, uint32_t index) {
  if ((uint64_t)index >= (uint64_t)array->capacity * 2 + 256)
    return true;
  if (index < 256 || !array->present)
    return false;
  // Repeated gaps can outrun the population even when each write fits the
  // next geometric allocation. Count only enough occupied slots to stay dense.
  uint32_t minimum = index / 8;
  uint32_t present = 0;
  size_t words = array_presence_words(array->extent);
  for (size_t i = 0; i < words; ++i) {
    present += __builtin_popcountll(array->present[i]);
    if (present >= minimum)
      return false;
  }
  return true;
}

static void element_define(tsarray *array, tsstr *key, uint32_t index,
                           tsv value) {
  if (!array->sparse && index >= array->capacity &&
      sparse_growth(array, index)) {
    array_use_sparse(array);
  }
  if (array->sparse) {
    define(&array->object, key ? key : num_to_str(index), value, DATA_PROPERTY);
  } else {
    tselementrep rep = dense_write_rep(array->rep, value);
    uint32_t capacity = array->capacity;
    if (index >= capacity) {
      uint64_t grow = (uint64_t)capacity * 2 + 8;
      if (grow < (uint64_t)index + 1)
        grow = (uint64_t)index + 1;
      capacity = grow > UINT32_MAX ? UINT32_MAX : (uint32_t)grow;
    }
    if (capacity != array->capacity || rep != array->rep)
      dense_resize(array, rep, capacity);
    if (index > array->extent)
      dense_holes(array);
    if (array->present)
      set_present(array, index);
    dense_write(array, index, value);
    if (index >= array->extent)
      array->extent = index + 1;
  }
  if (index >= array->length)
    array->length = index + 1;
}

static tsv invalid_array_length(void) {
  return range_error("Invalid array length");
}

static void array_truncate(tsarray *array, uint32_t length) {
  if (array->sparse) {
    tsproperties *p = &array->object.properties;
    if (p->count) {
      use_dictionary(&array->object);
      uint32_t out = 0;
      for (uint32_t i = 0; i < p->count; i++) {
        uint32_t index = array_index(p->dictionary[i].key);
        if (index != UINT32_MAX && index >= length)
          continue;
        p->dictionary[out] = p->dictionary[i];
        p->slots[out++] = p->slots[i];
      }
      p->count = out;
      index_dictionary(p);
    }
  } else if (length < array->extent) {
    if (array->present) {
      // Bits beyond extent are already clear. Preserve the live prefix of
      // the boundary word and clear every following word that held elements.
      if (length % 64)
        array->present[length / 64] &= presence_prefix(length);
      size_t first = array_presence_words(length);
      memset(array->present + first, 0,
             (array_presence_words(array->extent) - first) *
                 sizeof *array->present);
    }
    array->extent = length;
  }
  array->length = length;
}

static bool array_length_value(tsv value, uint32_t *length) {
  // ArraySetLength performs two independent coercions.
  double first, second;
  if (!numeric_value(value, &first) || !numeric_value(value, &second))
    return false;
  double modulo = isfinite(first) ? fmod(trunc(first), 4294967296.0) : 0;
  if (modulo < 0)
    modulo += 4294967296.0;
  if (modulo != second) {
    invalid_array_length();
    return false;
  }
  *length = (uint32_t)modulo;
  return true;
}

static bool update_array_length(tsarray *array, uint32_t length) {
  if (length >= array->length) {
    array->length = length;
    return true;
  }
  uint32_t allowed = length;
  if (array->sparse) {
    const tsproperty *fields = fields_of(&array->object);
    for (uint32_t i = 0; i < array->object.properties.count; i++) {
      uint32_t index = array_index(fields[i].key);
      if (index != UINT32_MAX && index >= allowed &&
          !(fields[i].flags & CONFIGURABLE))
        allowed = index + 1;
    }
  }
  array_truncate(array, allowed);
  return allowed == length;
}

static tsv blocked_array_length(uint32_t length) {
  char message[90];
  snprintf(message, sizeof message,
           "Cannot delete property '%u' of [object Array]", length - 1);
  type_error(message);
  return TSV_EXCEPTION;
}

#define ELEMENT_SLOT (UINT64_C(1) << 32)
#define LENGTH_SLOT (UINT64_C(1) << 33)
#define TYPED_ELEMENT_SLOT (UINT64_C(1) << 63)
#define MISSING_SLOT UINT64_MAX
// An invalid canonical numeric index stops the prototype walk.
#define INTEGER_INDEX_BARRIER (UINT64_MAX - 1)

RT_INLINE uint64_t own_slot_with_index_miss(tsobject *obj, tsstr *key,
                                            uint64_t index_miss) {
  if (is_typed_array(obj)) {
    double index;
    if (binary_numeric_key(key, &index))
      return binary_valid_index((tsview *)obj, index)
                 ? TYPED_ELEMENT_SLOT | (uint64_t)index
                 : index_miss;
  }
  if (obj->header.kind == TSV_HEAP_ARRAY) {
    if (str_eq(key, key_length()))
      return LENGTH_SLOT;
    uint32_t index = array_index(key);
    if (dense_has((tsarray *)obj, index))
      return ELEMENT_SLOT | index;
  }
  uint32_t index = own_index(obj, key);
  return index == UINT32_MAX ? MISSING_SLOT : index;
}

static uint64_t own_slot(tsobject *obj, tsstr *key) {
  return own_slot_with_index_miss(obj, key, MISSING_SLOT);
}

static uint8_t slot_flags(tsobject *obj, uint64_t slot) {
  if (slot == LENGTH_SLOT)
    return ((tsarray *)obj)->length_readonly ? 0 : WRITABLE;
  if (slot & (ELEMENT_SLOT | TYPED_ELEMENT_SLOT))
    return DATA_PROPERTY;
  return fields_of(obj)[slot].flags;
}
