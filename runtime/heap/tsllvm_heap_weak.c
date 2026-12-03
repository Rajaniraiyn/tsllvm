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

static void heap_mark_registry_cells(tsheap_marker *marker,
                                     const tsfinalization_cell *cell) {
  for (; cell; cell = cell->next) {
    heap_mark_external(marker, sizeof *cell);
    heap_mark_boxed(marker, cell->holdings);
  }
}

static void heap_account_collection_table(tsheap_marker *marker,
                                          const tsordered_table *table) {
  heap_mark_external(marker, table->capacity * sizeof *table->buckets);
  heap_mark_external(marker, table->count * sizeof(tscollection_entry));
}

static void heap_mark_collection(tsheap_marker *marker,
                                 const tscollection *collection) {
  heap_mark_properties(marker, &collection->object);
  switch (collection->kind) {
  case COLLECTION_MAP:
  case COLLECTION_SET:
    heap_mark_collection_table(marker, &collection->data.table,
                               collection->kind == COLLECTION_MAP);
    // fall through
  case COLLECTION_WEAK_MAP:
  case COLLECTION_WEAK_SET:
    heap_account_collection_table(marker, &collection->data.table);
    break;
  case COLLECTION_FINALIZATION_REGISTRY:
    heap_mark_boxed(marker, collection->data.registry.cleanup);
    heap_mark_registry_cells(marker, collection->data.registry.cells);
    heap_mark_registry_cells(marker, collection->data.registry.cleared);
    break;
  case COLLECTION_WEAK_REF:
    break;
  }
}

static bool heap_is_live(const tsheap_marker *marker, tsv value) {
  tsheap_slot slot = heap_lookup(&marker->index, heap_unbox_root(value));
  return !slot.page || (*heap_slot_layout(slot) & HEAP_MARKED);
}

static void heap_clear_registry(const tsheap_marker *marker,
                                tscollection *collection) {
  for (tsfinalization_cell *cell = collection->data.registry.cleared; cell;
       cell = cell->next)
    if (!heap_is_live(marker, cell->token))
      cell->token = TSV_UNDEFINED;

  tsfinalization_cell **link = &collection->data.registry.cells;
  while (*link) {
    tsfinalization_cell *cell = *link;
    if (!heap_is_live(marker, cell->token))
      cell->token = TSV_UNDEFINED;
    if (heap_is_live(marker, cell->target)) {
      link = &cell->next;
    } else {
      *link = cell->next;
      cell->target = TSV_UNDEFINED;
      cell->next = collection->data.registry.cleared;
      collection->data.registry.cleared = cell;
    }
  }
  enqueue_finalization(collection);
}

static void heap_prune_finalization_jobs(const tsheap_marker *marker) {
  tsjob **link = &finalization_jobs.first;
  finalization_jobs.last = NULL;
  while (*link) {
    tsfinalization_job *job = (tsfinalization_job *)*link;
    if (heap_is_live(marker, collection_object_value(&job->registry->object))) {
      finalization_jobs.last = *link;
      link = &job->job.next;
    } else {
      *link = job->job.next;
      free(job);
    }
  }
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

static void heap_clear_atomic_waiters(const tsheap_marker *marker) {
  for (tsatomic_waiter *waiter = atomics_waiters, *next; waiter;
       waiter = next) {
    next = waiter->next;
    if (waiter->location.buffer &&
        !heap_is_live(marker, boxed_object(waiter->location.buffer))) {
      // A collected backing store can never match a future notify, even if
      // its allocation address is reused. Finite waiters still have a result.
      waiter->location.buffer = NULL;
      if (!waiter->deadline) {
        remove_atomic_waiter(waiter);
        free(waiter);
      }
    }
  }
}

static void heap_clear_weak_entries(const tsheap_marker *marker) {
  if (RT_LINKED(TSLLVM_LINK_HOST_JOBS)) {
    heap_prune_finalization_jobs(marker);
    heap_clear_atomic_waiters(marker);
  }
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
    case COLLECTION_FINALIZATION_REGISTRY:
      if (RT_LINKED(TSLLVM_LINK_HOST_JOBS))
        heap_clear_registry(marker, collection);
      break;
    default:
      break;
    }
  }
}
