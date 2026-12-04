// Included by tsllvm_collections.c. The hash index and iteration order are
// independent. See V8 OrderedHashTable for the ordered collection precedent:
// https://chromium.googlesource.com/v8/v8/+/ae8f83fe08f877d769ce8da8271ee49c6bc92e68/src/objects/ordered-hash-table.h
typedef enum {
  KEY_EMPTY,
  KEY_I32,
  KEY_STRING,
  KEY_BOXED,
} tskeylayout;

typedef struct {
  tsv value;
  uint64_t hash;
  uint64_t bits;
  tskeylayout layout;
} tscollection_key;

struct tscollection_entry {
  tscollection_entry *previous, *next;
  tscollection_cursor *cursors;
  uint64_t key, hash;
  tsv value;
};

typedef struct {
  tscollection_entry order;
  tscollection_entry **buckets;
  size_t capacity, count, occupied;
  tskeylayout layout;
  bool allow_linear;
} tsordered_table;

#define COLLECTION_DELETED ((tscollection_entry *)(uintptr_t)1)
#define COLLECTION_LINEAR_LIMIT 4

static uint64_t collection_hash(uint64_t value) {
  value = (value ^ (value >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
  value = (value ^ (value >> 27)) * UINT64_C(0x94d049bb133111eb);
  return value ^ (value >> 31);
}

static tscollection_key collection_key(tsv value) {
  if (is_num(value)) {
    double number = to_d(value);
    if (number == 0)
      value = from_d(0);
    if (number >= INT32_MIN && number <= INT32_MAX &&
        number == (int32_t)number) {
      uint64_t bits = (uint32_t)(int32_t)number;
      return (tscollection_key){value, collection_hash(bits), bits, KEY_I32};
    }
    if (isnan(number))
      value = from_d(NAN);
  } else if (is_str(value)) {
    tsstr *string = as_str(value);
    uint64_t hash = UINT64_C(14695981039346656037);
    for (uint32_t i = 0; i < string->len; i++)
      hash = (hash ^ string->units[i]) * UINT64_C(1099511628211);
    return (tscollection_key){value, collection_hash(hash), (uintptr_t)string,
                              KEY_STRING};
  }
  if (is_bigint(value) && !is_small_bigint(value)) {
    const tsbigint *big = as_bigint(value);
    uint64_t hash = UINT64_C(14695981039346656037) ^ big->negative;
    for (uint32_t i = 0; i < big->count; i++)
      hash = (hash ^ big->digits[i]) * UINT64_C(1099511628211);
    return (tscollection_key){value, collection_hash(hash), value, KEY_BOXED};
  }
  return (tscollection_key){value, collection_hash(value), value, KEY_BOXED};
}

static tsv decode_collection_key(tskeylayout layout, uint64_t bits) {
  if (layout == KEY_I32)
    return from_d((int32_t)(uint32_t)bits);
  if (layout == KEY_STRING)
    return from_str((tsstr *)(uintptr_t)bits);
  return bits;
}

static tsv collection_entry_key(const tsordered_table *table,
                                const tscollection_entry *entry) {
  return decode_collection_key(table->layout, entry->key);
}

static bool collection_key_equal(tskeylayout layout, uint64_t stored,
                                 tscollection_key key) {
  if (layout == KEY_I32)
    return stored == key.bits;
  if (layout == KEY_STRING)
    return str_eq((tsstr *)(uintptr_t)stored, as_str(key.value));
  return stored == key.value ||
         (key.layout == KEY_STRING && is_str(stored) &&
          str_eq(as_str(stored), as_str(key.value))) ||
         (is_bigint(key.value) && is_bigint(stored) &&
          bigint_equal(stored, key.value));
}

static tscollection_entry **collection_bucket(tsordered_table *table,
                                              tscollection_key key) {
  size_t mask = table->capacity - 1;
  size_t i = key.hash & mask;
  tscollection_entry **deleted = NULL;
  for (;;) {
    tscollection_entry **slot = &table->buckets[i];
    tscollection_entry *entry = *slot;
    if (!entry)
      return deleted ? deleted : slot;
    if (entry == COLLECTION_DELETED) {
      if (!deleted)
        deleted = slot;
    } else if (entry->hash == key.hash &&
               collection_key_equal(table->layout, entry->key, key)) {
      return slot;
    }
    i = (i + 1) & mask;
  }
}

static tscollection_entry *collection_linear_find(const tsordered_table *table,
                                                  tscollection_key key) {
  for (tscollection_entry *entry = table->order.next; entry;
       entry = entry->next)
    if (entry->hash == key.hash &&
        collection_key_equal(table->layout, entry->key, key))
      return entry;
  return NULL;
}

static tscollection_entry *collection_find(tsordered_table *table, tsv value) {
  if (!table->count)
    return NULL;
  tscollection_key key = collection_key(value);
  if (table->layout != KEY_BOXED && table->layout != key.layout)
    return NULL;
  if (!table->capacity)
    return collection_linear_find(table, key);
  tscollection_entry *entry = *collection_bucket(table, key);
  return entry != COLLECTION_DELETED ? entry : NULL;
}

static void collection_rehash(tsordered_table *table, size_t capacity) {
  if (capacity > SIZE_MAX / sizeof(*table->buckets))
    fatal("collection capacity exceeded");
  tscollection_entry **buckets = xcalloc(capacity, sizeof *buckets);
  size_t mask = capacity - 1;
  for (tscollection_entry *entry = table->order.next; entry;
       entry = entry->next) {
    size_t i = entry->hash & mask;
    while (buckets[i])
      i = (i + 1) & mask;
    buckets[i] = entry;
  }
  free(table->buckets);
  table->buckets = buckets;
  if (capacity > table->capacity)
    heap_charge_allocation((capacity - table->capacity) * sizeof *buckets);
  table->capacity = capacity;
  table->occupied = table->count;
}

static void collection_put(tsordered_table *table, tsv value, tsv payload) {
  tscollection_key key = collection_key(value);
  if (table->layout != key.layout && table->layout != KEY_BOXED) {
    if (!table->count) {
      table->layout = key.layout;
    } else {
      for (tscollection_entry *entry = table->order.next; entry;
           entry = entry->next)
        entry->key = collection_entry_key(table, entry);
      table->layout = KEY_BOXED;
    }
  }
  if (!table->capacity) {
    if (table->allow_linear) {
      tscollection_entry *entry = collection_linear_find(table, key);
      if (entry) {
        entry->value = payload;
        return;
      }
      if (table->count == COLLECTION_LINEAR_LIMIT)
        collection_rehash(table, 4 * COLLECTION_LINEAR_LIMIT);
    } else {
      collection_rehash(table, 8);
    }
  }
  tscollection_entry **slot = NULL;
  if (table->capacity) {
    slot = collection_bucket(table, key);
    if (*slot && *slot != COLLECTION_DELETED) {
      (*slot)->value = payload;
      return;
    }
    if (table->occupied >= table->capacity / 2) {
      // Rehashing in place only pays off when it frees many buckets. Grow
      // once live entries fill 3/8 of the table, so the next rehash is at
      // least capacity/8 insertions away and delete-insert churn on a table
      // of stable size stays amortized O(1).
      size_t capacity = table->capacity;
      if (table->count >= capacity / 2 - capacity / 8) {
        if (capacity > SIZE_MAX / 2)
          fatal("collection capacity exceeded");
        capacity *= 2;
      }
      collection_rehash(table, capacity);
      slot = collection_bucket(table, key);
    }
    if (!*slot)
      table->occupied++;
  }
  tscollection_entry *entry = xrealloc(NULL, sizeof *entry);
  heap_charge_allocation(sizeof *entry);
  tscollection_entry *tail = table->order.previous;
  *entry = (tscollection_entry){.previous = tail,
                                .key = table->layout == KEY_BOXED ? key.value
                                                                  : key.bits,
                                .hash = key.hash,
                                .value = payload};
  tail->next = entry;
  table->order.previous = entry;
  if (slot)
    *slot = entry;
  table->count++;
}

// A cursor is anchored to the last entry it advanced over. Removing an
// anchor moves its cursors to its predecessor, which now links to the same
// next live entry. A cursor at the tail can still see future insertions.
static void collection_cursor_detach(tscollection_cursor *cursor) {
  *cursor->link = cursor->next;
  if (cursor->next)
    cursor->next->link = cursor->link;
  cursor->anchor = NULL;
}

static void collection_cursor_attach(tscollection_cursor *cursor,
                                     tscollection_entry *anchor) {
  *cursor = (tscollection_cursor){anchor, anchor->cursors, &anchor->cursors};
  if (cursor->next)
    cursor->next->link = &cursor->next;
  anchor->cursors = cursor;
}

static tscollection_entry *collection_cursor_step(tscollection_cursor *cursor) {
  tscollection_entry *entry = cursor->anchor->next;
  collection_cursor_detach(cursor);
  if (entry)
    collection_cursor_attach(cursor, entry);
  return entry;
}

static void collection_move_cursors(tscollection_entry *from,
                                    tscollection_entry *to) {
  while (from->cursors) {
    tscollection_cursor *cursor = from->cursors;
    collection_cursor_detach(cursor);
    collection_cursor_attach(cursor, to);
  }
}

static bool collection_delete(tsordered_table *table, tsv value) {
  if (!table->count)
    return false;
  tscollection_key key = collection_key(value);
  if (table->layout != KEY_BOXED && table->layout != key.layout)
    return false;
  tscollection_entry **slot =
      table->capacity ? collection_bucket(table, key) : NULL;
  tscollection_entry *entry = slot ? *slot : collection_linear_find(table, key);
  if (!entry || entry == COLLECTION_DELETED)
    return false;
  if (slot)
    *slot = COLLECTION_DELETED;
  collection_move_cursors(entry, entry->previous);
  entry->previous->next = entry->next;
  if (entry->next)
    entry->next->previous = entry->previous;
  else
    table->order.previous = entry->previous;
  free(entry);
  table->count--;
  if (table->capacity > 8 && table->count <= table->capacity / 8)
    collection_rehash(table, table->capacity / 2);
  return true;
}

static void collection_clear(tsordered_table *table) {
  tscollection_entry *entry = table->order.next;
  while (entry) {
    tscollection_entry *next = entry->next;
    collection_move_cursors(entry, &table->order);
    free(entry);
    entry = next;
  }
  table->order.next = NULL;
  table->order.previous = &table->order;
  free(table->buckets);
  table->buckets = NULL;
  table->count = table->occupied = table->capacity = 0;
  table->layout = KEY_EMPTY;
}
