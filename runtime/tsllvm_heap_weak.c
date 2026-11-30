// Strong and weak collection edges use the same typed table as the runtime
// lookup path. Process ephemerons before clearing any weak field.
static void heap_mark_collection_table(tsheap_marker *marker,
                                       const tsordered_table *table,
                                       bool values) {
  for (const tscollection_entry *entry = table->order.next; entry;
       entry = entry->next) {
    heap_mark_boxed(marker, collection_entry_key(table, entry));
    if (values)
      heap_mark_boxed(marker, entry->value);
  }
}

static void heap_mark_collection(tsheap_marker *marker,
                                 const tscollection *collection) {
  heap_mark_properties(marker, &collection->object);
  if (collection->kind == COLLECTION_MAP || collection->kind == COLLECTION_SET)
    heap_mark_collection_table(marker, &collection->data.table,
                               collection->kind == COLLECTION_MAP);
}

static bool heap_is_live(const tsheap_marker *marker, tsv value) {
  tsheap_slot slot = heap_lookup(&marker->index, heap_unbox_root(value));
  return !slot.page || (*heap_slot_layout(slot) & HEAP_MARKED);
}

static void heap_mark_ephemerons(tsheap_marker *marker) {
  size_t count = marker->count;
  for (size_t i = 0; i < count; ++i) {
    tsheap_slot slot = marker->work[i];
    if (*heap_slot_layout(slot) != (HEAP_COLLECTION | HEAP_MARKED))
      continue;
    const tscollection *collection = heap_slot_base(slot);
    if (collection->kind != COLLECTION_WEAK_MAP)
      continue;
    const tsordered_table *table = &collection->data.table;
    for (const tscollection_entry *entry = table->order.next; entry;
         entry = entry->next) {
      if (heap_is_live(marker, collection_entry_key(table, entry)))
        heap_mark_boxed(marker, entry->value);
    }
  }
}

static void heap_clear_weak_entries(const tsheap_marker *marker) {
  for (size_t i = 0; i < marker->count; ++i) {
    tsheap_slot slot = marker->work[i];
    if (*heap_slot_layout(slot) != (HEAP_COLLECTION | HEAP_MARKED))
      continue;
    tscollection *collection = heap_slot_base(slot);
    switch (collection->kind) {
    case COLLECTION_WEAK_REF:
      if (!heap_is_live(marker, collection->data.target))
        collection->data.target = TSV_UNDEFINED;
      break;
    case COLLECTION_WEAK_SET:
    case COLLECTION_WEAK_MAP: {
      tsordered_table *table = &collection->data.table;
      for (tscollection_entry *entry = table->order.next; entry;) {
        tsv key = collection_entry_key(table, entry);
        entry = entry->next;
        if (!heap_is_live(marker, key))
          collection_delete(table, key);
      }
      break;
    }
    default:
      break;
    }
  }
}

// Cursors are intrusive into their table. Retire dead iterators before any
// table or iterator storage can be reclaimed, regardless of sweep order.
static void heap_detach_dead_collection_iterators(void) {
  for (tsheap_page *page = heap_pages; page; page = page->next)
    for (size_t i = 0; i < page->used; ++i)
      if (page->layouts[i] == HEAP_COLLECTION_ITERATOR) {
        tsheap_slot slot = {page, i};
        tscollection_iterator *iterator = heap_slot_base(slot);
        if (iterator->cursor.anchor)
          collection_cursor_detach(&iterator->cursor);
      }
}
