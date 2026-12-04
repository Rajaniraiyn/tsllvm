// Included after the marker. Free slots take their next index from the
// payload, so only live allocations require a layout byte.
#ifdef __GLIBC__
#include <malloc.h>
#endif

static void heap_drop_registry_cells(tsfinalization_cell *cell) {
  while (cell) {
    tsfinalization_cell *next = cell->next;
    free(cell);
    cell = next;
  }
}

static void heap_drop_pending_reactions(tsjobs *queue) {
  tsjob *job;
  while ((job = take_job(queue))) {
    tsreaction *reaction = (tsreaction *)job;
    // A managed target has its own arena lifetime. Other delivery payloads
    // are native records with one outstanding reaction or ready job owner.
    if (reaction->kind != DELIVER_MANAGED && reaction->kind != DELIVER_MODULE)
      free(reaction->target);
    free(reaction);
  }
}

static void heap_detach_record(tsiterator_record *record) {
  if (record->cursor.anchor)
    collection_cursor_detach(&record->cursor);
}

static void heap_prune_shape_transitions(const tsheap_index *index,
                                         tsshape *shape) {
  tsshape **link = &shape->transitions;
  while (*link) {
    tsshape *next = *link;
    tsheap_slot slot = heap_lookup(index, (uintptr_t)next);
    if (*heap_slot_layout(slot) & HEAP_MARKED)
      link = &next->sibling;
    else
      *link = next->sibling;
  }
}

// Unlink references to dead slots before releasing either side. Detach
// resources whose native teardown must run after sweep.
static tsffi_resource *heap_detach_dead_owners(const tsheap_index *index) {
  tsffi_resource *retired = NULL;
  heap_prune_shape_transitions(index, &empty_shape);
  for (tsheap_page *page = heap_pages; page; page = page->next)
    for (size_t i = 0; i < page->used; ++i) {
      tsheap_slot slot = {page, i};
      void *base = heap_slot_base(slot);
      switch (page->layouts[i]) {
      case HEAP_SHAPE | HEAP_MARKED:
        heap_prune_shape_transitions(index, base);
        break;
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
      case HEAP_INTL_SEGMENT_ITERATOR:
        // ICU borrows the input buffer. Close before dead strings are swept.
        segment_iterator_close(base);
        break;
      case HEAP_FFI_LIBRARY: {
        tsffi_library *library = base;
        tsffi_resource *resource = library->resource;
        if (resource) {
          library->resource = NULL;
          resource->closing = true;
          resource->next = retired;
          retired = resource;
        }
        break;
      }
      }
    }
  return retired;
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

static void heap_drop_slot(tsheap_slot slot) {
  switch (*heap_slot_layout(slot)) {
  case HEAP_SHAPE:
    release_shape_id(((tsshape *)heap_slot_base(slot))->id);
    break;
  case HEAP_ARRAY: {
    tsarray *array = heap_slot_base(slot);
    free(array->present);
    free(dense_storage(array));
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
    heap_drop_pending_reactions(
        &((tspromise *)heap_slot_base(slot))->reactions);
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
    if (page->layouts[i] != HEAP_FREE) {
#ifdef TSLLVM_HEAP_CENSUS
      census_retire(&page->census_slots[i]);
#endif
      heap_drop_slot(slot);
    }
    page->layouts[i] = HEAP_FREE;
#if !TSLLVM_HEAP_ASAN
    if (page->stride <= HEAP_SMALL_LIMIT) {
      memcpy(heap_slot_base(slot), &page->first_free, sizeof page->first_free);
      page->first_free = i + 1;
    }
#endif
  }
  return live;
}

static void heap_sweep(void) {
#ifdef TSLLVM_HEAP_CENSUS
  census_last_slot = NULL;
#endif
#if !TSLLVM_HEAP_ASAN
  memset(heap_current, 0, sizeof heap_current);
  memset(heap_reusable, 0, sizeof heap_reusable);
#endif
  for (tsheap_page **link = &heap_pages; *link;) {
    tsheap_page *page = *link;
    if (!heap_sweep_page(page)) {
      *link = page->next;
      heap_span_bytes -= sizeof *page + page->capacity * (page->stride + 1);
#if TSLLVM_HEAP_ASAN
      free(page->bytes);
#endif
#ifdef TSLLVM_HEAP_CENSUS
      free(page->census_slots);
#endif
      free(page);
      continue;
    }
#if !TSLLVM_HEAP_ASAN
    if (page->stride <= HEAP_SMALL_LIMIT &&
        (page->first_free || page->used < page->capacity)) {
      size_t index = page->stride / HEAP_QUANTUM - 1;
      page->reusable_next = heap_reusable[index];
      heap_reusable[index] = page;
    }
#endif
    link = &page->next;
  }
}

// dlclose can run native destructors. Complete heap mutation first.
static void heap_release_resources(tsffi_resource *retired) {
  while (retired) {
    tsffi_resource *resource = retired;
    retired = resource->next;
    resource->release(resource);
  }
}

#if TSLLVM_HEAP_ASAN
static void heap_sanitizer_teardown(void) {
  // Every slot is unmarked outside collection. Drop owned native storage
  // before LSan examines the remaining allocations at exit.
  tsheap_index index = heap_index();
  tsffi_resource *retired = heap_detach_dead_owners(&index);
  free(index.pages);
  // Shape release still needs the heap-allocated shape table. Drop every
  // payload while all of the backing blocks are still mapped.
  for (tsheap_page *page = heap_pages; page; page = page->next) {
    tsheap_slot slot = {page, 0};
    heap_drop_slot(slot);
    *heap_slot_layout(slot) = HEAP_FREE;
  }
  heap_sweep();
  heap_release_resources(retired);
}
#endif

// TSLLVM_GC_STATS: slot bytes by layout id (tsheap_layout order) at the
// last collection, occupied before the sweep and marked. Null unless the
// statistics were requested.
enum { HEAP_LAYOUT_LIMIT = HEAP_STACK_SNAPSHOT + 1 };
static size_t (*heap_layout_stats)[HEAP_LAYOUT_LIMIT];

static RT_COLD void heap_record_layout_stats(const tsheap_marker *marker) {
  memset(heap_layout_stats, 0, 2 * sizeof *heap_layout_stats);
  for (tsheap_page *page = heap_pages; page; page = page->next)
    for (size_t slot = 0; slot < page->used; ++slot) {
      unsigned layout = page->layouts[slot] & ~HEAP_MARKED;
      if (layout != HEAP_FREE && layout < HEAP_LAYOUT_LIMIT)
        heap_layout_stats[0][layout] += page->stride;
    }
  for (size_t i = 0; i < marker->count; ++i) {
    unsigned layout = *heap_slot_layout(marker->work[i]) & ~HEAP_MARKED;
    if (layout < HEAP_LAYOUT_LIMIT)
      heap_layout_stats[1][layout] += marker->work[i].page->stride;
  }
}

static RT_COLD bool heap_collect_published(tsheap_trace_stats *stats) {
  if (heap_has_opaque_allocations)
    return false;
  tsheap_marker marker = {.index = heap_index()};
  heap_mark_roots(&marker);
  heap_mark_closure(&marker);
  if (heap_layout_stats)
    heap_record_layout_stats(&marker);
  if (stats)
    *stats = marker.stats;
  heap_clear_weak_entries(&marker);
  tsffi_resource *retired = heap_detach_dead_owners(&marker.index);
#ifdef __GLIBC__
  size_t span_bytes_before_sweep = heap_span_bytes;
#endif
  heap_sweep();
  heap_mark_dispose(&marker, false);
#ifdef __GLIBC__
  // Freeing a span may leave its pages resident in the libc arena.
  if (heap_span_bytes < span_bytes_before_sweep)
    malloc_trim(0);
#endif
  heap_release_resources(retired);
  return true;
}

bool tsllvm_rt_heap_collect_explicit(void) {
  return heap_collect_published(NULL);
}
