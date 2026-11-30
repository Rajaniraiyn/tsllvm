// Included after the marker. Free slots take their next index from the
// payload, so only live allocations require a layout byte.
static void heap_drop_registry_cells(tsfinalization_cell *cell) {
  while (cell) {
    tsfinalization_cell *next = cell->next;
    free(cell);
    cell = next;
  }
}

static void heap_drop_pending_reactions(tsreaction *reaction) {
  while (reaction) {
    tsreaction *next = reaction->pending_next;
    // A managed target has its own arena lifetime. Other delivery payloads
    // are native records with one outstanding reaction or ready job owner.
    if (reaction->kind != DELIVER_MANAGED && reaction->kind != DELIVER_MODULE)
      free(reaction->target);
    free(reaction);
    reaction = next;
  }
}

static void heap_drop_disposal_resources(tsdisposable_resource *entry) {
  while (entry) {
    tsdisposable_resource *previous = entry->previous;
    free(entry);
    entry = previous;
  }
}

static void heap_detach_record(tsiterator_record *record) {
  if (record->cursor.anchor)
    collection_cursor_detach(&record->cursor);
}

// Cursor links refer to both the iterator and its collection's storage.
// Unlink all dead cursors before releasing either side.
static void heap_detach_dead_iterators(void) {
  for (tsheap_page *page = heap_pages; page; page = page->next)
    for (size_t i = 0; i < page->used; ++i) {
      tsheap_slot slot = {page, i};
      void *base = heap_slot_base(slot);
      switch (page->layouts[i]) {
      case HEAP_COLLECTION_ITERATOR: {
        tscollection_iterator *iterator = base;
        if (iterator->cursor.anchor)
          collection_cursor_detach(&iterator->cursor);
        break;
      }
      case HEAP_ITERATOR_RECORD:
        heap_detach_record(base);
        break;
      case HEAP_WRAPPED_ITERATOR:
        heap_detach_record(&((tswrapped_iterator *)base)->source);
        break;
      case HEAP_ITERATOR_HELPER: {
        tsiterator_helper *helper = base;
        heap_detach_record(&helper->source);
        heap_detach_record(&helper->inner);
        break;
      }
      case HEAP_ASYNC_ITERATOR:
        heap_detach_record(&((tsasync_iterator *)base)->iterator);
        break;
      }
    }
}

static void heap_drop_slot(tsheap_slot slot) {
  switch (*heap_slot_layout(slot)) {
  case HEAP_DISPOSABLE_STACK:
    heap_drop_disposal_resources(
        ((tsdisposable_stack *)heap_slot_base(slot))->resources);
    break;
  case HEAP_DISPOSAL_SCOPE:
    heap_drop_disposal_resources(
        *(tsdisposable_resource **)heap_slot_base(slot));
    break;
  case HEAP_ARRAY: {
    tsarray *array = heap_slot_base(slot);
    free(array->present);
    free(array->elements);
    break;
  }
  case HEAP_CLASS:
    free(((tsclass *)heap_slot_base(slot))->fields);
    break;
  case HEAP_BUFFER: {
    tsbuffer *buffer = heap_slot_base(slot);
    if (!buffer->external)
      free(buffer->bytes);
    break;
  }
  case HEAP_PROMISE:
    heap_drop_pending_reactions(((tspromise *)heap_slot_base(slot))->first);
    break;
  case HEAP_ASYNC_GENERATOR: {
    tsasync_request *request =
        ((tsasync_generator *)heap_slot_base(slot))->first;
    while (request) {
      tsasync_request *next = request->next;
      free(request);
      request = next;
    }
    break;
  }
  case HEAP_COLLECTION: {
    tscollection *collection = heap_slot_base(slot);
    if (collection->kind <= COLLECTION_WEAK_SET)
      collection_clear(&collection->data.table);
    else if (collection->kind == COLLECTION_FINALIZATION_REGISTRY) {
      heap_drop_registry_cells(collection->data.registry.cells);
      heap_drop_registry_cells(collection->data.registry.cleared);
    }
    break;
  }
  }
}

static bool heap_sweep_page(tsheap_page *page) {
  bool live = false;
  page->first_free = 0;
  for (size_t i = 0; i < page->used; ++i) {
    if (page->layouts[i] & HEAP_MARKED) {
      page->layouts[i] &= ~HEAP_MARKED;
      live = true;
      continue;
    }
    tsheap_slot slot = {page, i};
    if (page->layouts[i] != HEAP_FREE)
      heap_drop_slot(slot);
    page->layouts[i] = HEAP_FREE;
    if (page->stride <= HEAP_SMALL_LIMIT) {
      memcpy(heap_slot_base(slot), &page->first_free, sizeof page->first_free);
      page->first_free = i + 1;
    }
  }
  return live;
}

static void heap_sweep(void) {
  memset(heap_current, 0, sizeof heap_current);
  memset(heap_reusable, 0, sizeof heap_reusable);
  for (tsheap_page **link = &heap_pages; *link;) {
    tsheap_page *page = *link;
    if (!heap_sweep_page(page)) {
      *link = page->next;
      heap_span_bytes -= sizeof *page + page->capacity * (page->stride + 1);
      free(page);
      continue;
    }
    if (page->stride <= HEAP_SMALL_LIMIT &&
        (page->first_free || page->used < page->capacity)) {
      size_t index = page->stride / HEAP_QUANTUM - 1;
      page->reusable_next = heap_reusable[index];
      heap_reusable[index] = page;
    }
    link = &page->next;
  }
}

// Unknown layouts may own external allocations even when unreachable. Refuse
// reclamation until every allocation has a known tracing and drop contract.
static bool heap_sweep_layouts_known(void) {
  for (const tsheap_page *page = heap_pages; page; page = page->next)
    for (size_t i = 0; i < page->used; ++i)
      if ((page->layouts[i] & ~HEAP_MARKED) == HEAP_OPAQUE)
        return false;
  return true;
}

static RT_COLD bool heap_collect_published(tsheap_trace_stats *stats) {
  if (!heap_sweep_layouts_known())
    return false;
  tsheap_marker marker = {.index = heap_index()};
  heap_visit_explicit_roots(&marker.index, heap_mark_root, &marker);
  heap_mark_closure(&marker);
  if (stats)
    *stats = marker.stats;
  heap_clear_weak_entries(&marker);
  heap_detach_dead_iterators();
  heap_sweep();
  heap_mark_dispose(&marker, false);
  return true;
}

bool tsllvm_rt_heap_collect_explicit(void) {
  return heap_collect_published(NULL);
}
