// Included at the end of the executable runtime so it can use the same
// physical layouts as property access and call lowering.
#include "tsllvm_heap_trace.h"

enum { HEAP_MARKED = 0x80 };
_Static_assert((unsigned)HEAP_FFI_LIBRARY < HEAP_MARKED,
               "heap layout must fit the side byte");

typedef struct {
  tsheap_index index;
  tsheap_slot *work;
  size_t count, capacity;
  tsheap_trace_stats stats;
} tsheap_marker;

static void heap_mark_address(tsheap_marker *marker, uintptr_t address) {
  tsheap_slot slot = heap_lookup(&marker->index, address);
  if (!slot.page)
    return;
  unsigned char *layout = heap_slot_layout(slot);
#ifdef TSLLVM_HEAP_CENSUS
  census_visit_site(&slot.page->census_slots[slot.offset],
                    (*layout & HEAP_MARKED) != 0);
#endif
  if (*layout & HEAP_MARKED)
    return;
  *layout |= HEAP_MARKED;
  if (marker->count == marker->capacity) {
    if (marker->capacity > SIZE_MAX / 2 / sizeof *marker->work)
      fatal("heap worklist is too large");
    marker->capacity = marker->capacity ? marker->capacity * 2 : 64;
    marker->work =
        xrealloc(marker->work, marker->capacity * sizeof *marker->work);
  }
  marker->work[marker->count++] = slot;
  marker->stats.live_bytes += slot.page->stride;
}

static void heap_mark_raw(tsheap_marker *marker, const void *pointer) {
  heap_mark_address(marker, (uintptr_t)pointer);
}

static void heap_mark_boxed(tsheap_marker *marker, tsv value) {
  heap_mark_address(marker, heap_unbox_root(value));
}

static void heap_mark_root(void *owner, void *context) {
  heap_mark_raw(context, owner);
}

static void heap_mark_external(tsheap_marker *marker, size_t bytes) {
  size_t *total = &marker->stats.external_bytes;
  *total = bytes > SIZE_MAX - *total ? SIZE_MAX : *total + bytes;
}

static void heap_mark_properties(tsheap_marker *marker, const tsobject *obj) {
  const tsproperties *p = &obj->properties;
  heap_mark_boxed(marker, p->prototype);
  if (obj->has_wrapped)
    heap_mark_boxed(marker, obj->wrapped);
  heap_mark_raw(marker, obj->private_elements);
  for (const tswatchlink *link = p->watchpoints; link; link = link->next) {
    heap_mark_raw(marker, link);
    heap_mark_raw(marker, link->point->key);
  }
  heap_mark_raw(marker, p->slots);
  heap_mark_raw(marker, p->dictionary);
  heap_mark_raw(marker, p->dictionary_indices);
  if (!p->dictionary)
    heap_mark_raw(marker, shape_of(obj));

  const tsproperty *fields = fields_of(obj);
  for (uint32_t i = 0; i < p->count; ++i) {
    const tsproperty *field = &fields[i];
    uint64_t value = p->slots[i];
    heap_mark_raw(marker, field->key);
    if (field->flags & NATIVE_PROPERTY) {
      const tsnative_method *method = (const tsnative_method *)(uintptr_t)value;
      heap_mark_boxed(marker, method->value);
    } else if (field->flags & (ACCESSOR | MAPPED)) {
      heap_mark_address(marker, value);
    } else if (!(field->flags & RAW_PROPERTY)) {
      switch (tsfield_edge(field->field)) {
      case TSLLVM_EDGE_NONE:
        break;
      case TSLLVM_EDGE_RAW:
        heap_mark_address(marker, value);
        break;
      case TSLLVM_EDGE_BOXED:
        heap_mark_boxed(marker, value);
        break;
      }
    }
  }
}

static void heap_mark_accessor(tsheap_marker *marker, const tsaccessor *pair) {
  heap_mark_boxed(marker, pair->get);
  heap_mark_boxed(marker, pair->set);
}

#include "tsllvm_heap_dispatch.c"
#include "tsllvm_heap_static.c"
#include "tsllvm_heap_weak.c"

static void heap_mark_iterator_record(tsheap_marker *marker,
                                      const tsiterator_record *record) {
  heap_mark_boxed(marker, record->iterator);
  heap_mark_boxed(marker, record->next);
  heap_mark_boxed(marker, record->array);
  heap_mark_boxed(marker, record->collection);
}

static void heap_mark_frame_slots(tsheap_marker *marker,
                                  const tsresume_frame *frame) {
  if (!frame->edges || frame->state == FRAME_COMPLETED)
    return;
  const uint64_t *slots = (const uint64_t *)(frame + 1);
  for (size_t i = 0; frame->edges[i] != TSLLVM_FRAME_EDGE_END; ++i) {
    if (frame->edges[i] == TSLLVM_EDGE_BOXED)
      heap_mark_boxed(marker, slots[i]);
    else if (frame->edges[i] == TSLLVM_EDGE_RAW)
      heap_mark_address(marker, slots[i]);
  }
}

#include "tsllvm_heap_ffi.c"
#include "tsllvm_heap_promise.c"

static void heap_mark_children(tsheap_marker *marker, tsheap_slot slot) {
  void *base = heap_slot_base(slot);
  switch ((tsheap_layout)(*heap_slot_layout(slot) & ~HEAP_MARKED)) {
  case HEAP_FREE:
    abort();
  case HEAP_OPAQUE:
    ++marker->stats.opaque_allocations;
    break;
  case HEAP_LEAF:
    break;
  case HEAP_CELL:
    heap_mark_boxed(marker, *(const tsv *)base);
    break;
  case HEAP_STRING:
    heap_mark_raw(marker, ((const tsstr *)base)->buffer);
    break;
  case HEAP_OBJECT:
    heap_mark_properties(marker, base);
    break;
  case HEAP_FFI_LIBRARY:
    heap_mark_ffi_library(marker, base);
    break;
  case HEAP_URL_PARAMS: {
    const tsquery_params *params = base;
    heap_mark_properties(marker, &params->object);
    heap_mark_raw(marker, params->pairs);
    heap_mark_raw(marker, params->serialized);
    for (size_t i = 0; i < params->length; ++i) {
      heap_mark_raw(marker, params->pairs[i].name);
      heap_mark_raw(marker, params->pairs[i].value);
    }
    break;
  }
  case HEAP_URL_PARAMS_ITERATOR: {
    const tsquery_iterator *iterator = base;
    heap_mark_properties(marker, &iterator->object);
    heap_mark_raw(marker, iterator->params);
    break;
  }
  case HEAP_DISPOSABLE_STACK: {
    const tsdisposable_stack *stack = base;
    heap_mark_properties(marker, &stack->object);
    heap_mark_raw(marker, stack->resources);
    break;
  }
  case HEAP_DISPOSAL_SCOPE:
    heap_mark_raw(marker, *(tsdisposable_resource **)base);
    break;
  case HEAP_DISPOSABLE_RESOURCE: {
    const tsdisposable_resource *resource = base;
    heap_mark_raw(marker, resource->previous);
    heap_mark_boxed(marker, resource->value);
    heap_mark_boxed(marker, resource->method);
    break;
  }
  case HEAP_ASYNC_DISPOSAL: {
    const tsasync_disposal *state = base;
    heap_mark_raw(marker, state->promise);
    heap_mark_raw(marker, state->resources);
    heap_mark_boxed(marker, state->error);
    break;
  }
  case HEAP_ARRAY: {
    const tsarray *array = base;
    heap_mark_properties(marker, &array->object);
    heap_mark_external(marker, (size_t)array->capacity *
                                   (array->rep == ELEMENT_I32 ? 4 : 8));
    if (array->present)
      heap_mark_external(marker, array_presence_words(array->capacity) *
                                     sizeof *array->present);
    if (array->rep == ELEMENT_TAGGED)
      for (uint32_t i = 0; i < array->extent; ++i)
        if (dense_has(array, i))
          heap_mark_boxed(marker, ((const tsv *)array->elements)[i]);
    break;
  }
  case HEAP_FUNCTION: {
    const tsfunction *fn = base;
    heap_mark_properties(marker, &fn->object);
    heap_mark_boxed(marker, fn->name);
    heap_mark_boxed(marker, fn->source);
    heap_mark_boxed(marker, fn->home);
    heap_mark_raw(marker, fn->class);
    for (uint64_t i = 0; i < fn->count; ++i) {
      // The current capture ABI stores a boxed value or a raw cell alias in
      // the same word. Validate either representation against the index.
      uint64_t word;
      memcpy(&word, &fn->captures[i], sizeof word);
      heap_mark_address(
          marker, word <= TSV_POINTER_MASK ? word : heap_unbox_root(word));
    }
    break;
  }
  case HEAP_ACCESSOR:
    heap_mark_accessor(marker, base);
    break;
  case HEAP_WATCH_LINK: {
    const tswatchlink *link = base;
    heap_mark_raw(marker, link->next);
    heap_mark_raw(marker, link->point);
    heap_mark_raw(marker, link->point->key);
    break;
  }
  case HEAP_PRIVATE_ELEMENT: {
    const tsprivate *element = base;
    heap_mark_raw(marker, element->next);
    heap_mark_raw(marker, element->key);
    heap_mark_boxed(marker, element->brand);
    if (element->kind == PRIVATE_STACK)
      heap_mark_raw(marker, element->stack);
    else if (element->kind != PRIVATE_CALL_SITE)
      heap_mark_boxed(marker, element->value);
    heap_mark_accessor(marker, &element->accessor);
    break;
  }
  case HEAP_STACK_SNAPSHOT: {
    const tsstack_snapshot *stack = base;
    heap_mark_boxed(marker, stack->formatted);
    for (size_t i = 0; i < stack->count; ++i) {
      heap_mark_boxed(marker, stack->frames[i].function);
      heap_mark_boxed(marker, stack->frames[i].receiver);
      heap_mark_boxed(marker, stack->frames[i].name);
      heap_mark_boxed(marker, stack->frames[i].type);
      heap_mark_boxed(marker, stack->frames[i].method);
    }
    break;
  }
  case HEAP_CLASS: {
    const tsclass *class = base;
    heap_mark_boxed(marker, class->prototype);
    heap_mark_boxed(marker, class->predicted_prototype);
    heap_mark_raw(marker, class->predicted_layout);
    heap_mark_raw(marker, class->initial_layout);
    heap_mark_raw(marker, class->methods);
    heap_mark_external(marker, class->field_capacity * sizeof *class->fields);
    for (size_t i = 0; i < class->field_count; ++i) {
      heap_mark_raw(marker, class->fields[i].key);
      heap_mark_boxed(marker, class->fields[i].initializer);
    }
    break;
  }
  case HEAP_SHAPE: {
    const tsshape *shape = base;
    for (uint32_t i = 0; i < shape->count; ++i)
      heap_mark_raw(marker, shape->fields[i].key);
    break;
  }
  case HEAP_COLLECTION:
    heap_mark_collection(marker, base);
    break;
  case HEAP_COLLECTION_ITERATOR: {
    const tscollection_iterator *iterator = base;
    heap_mark_properties(marker, &iterator->object);
    heap_mark_raw(marker, iterator->source);
    break;
  }
  case HEAP_BUFFER: {
    const tsbuffer *buffer = base;
    heap_mark_properties(marker, &buffer->object);
    if (buffer->bytes && !buffer->external)
      heap_mark_external(marker, buffer->length ? buffer->length : 1);
    break;
  }
  case HEAP_VIEW: {
    const tsview *view = base;
    heap_mark_properties(marker, &view->object);
    heap_mark_boxed(marker, view->buffer);
    break;
  }
  case HEAP_FOR_IN: {
    const tsforin *iterator = base;
    heap_mark_boxed(marker, iterator->receiver);
    heap_mark_raw(marker, iterator->keys);
    if (iterator->keys)
      for (uint32_t i = iterator->pos; i < iterator->count; ++i)
        heap_mark_raw(marker, iterator->keys[i]);
    break;
  }
  case HEAP_NATIVE_ITERATOR: {
    const tsnative_iterator *iterator = base;
    heap_mark_properties(marker, &iterator->object);
    heap_mark_boxed(marker, iterator->source);
    break;
  }
  case HEAP_INTL_SEGMENT_ITERATOR: {
    const tssegment_iterator *iterator = base;
    heap_mark_properties(marker, &iterator->object);
    heap_mark_boxed(marker, iterator->input);
    break;
  }
  case HEAP_ITERATOR_RECORD:
    heap_mark_iterator_record(marker, base);
    break;
  case HEAP_WRAPPED_ITERATOR: {
    const tswrapped_iterator *iterator = base;
    heap_mark_properties(marker, &iterator->object);
    heap_mark_iterator_record(marker, &iterator->source);
    break;
  }
  case HEAP_ITERATOR_HELPER: {
    const tsiterator_helper *helper = base;
    heap_mark_properties(marker, &helper->object);
    heap_mark_boxed(marker, helper->callback);
    heap_mark_iterator_record(marker, &helper->source);
    if (helper->inner_open)
      heap_mark_iterator_record(marker, &helper->inner);
    for (uint64_t i = helper->concat_index; i < helper->concat_count; ++i) {
      heap_mark_boxed(marker, helper->concat[i].object);
      heap_mark_boxed(marker, helper->concat[i].method);
    }
    break;
  }
  case HEAP_ASYNC_ITERATOR:
    heap_mark_iterator_record(marker,
                              &((const tsasync_iterator *)base)->iterator);
    break;
  case HEAP_ARRAY_FROM_ASYNC: {
    const tsarray_from_async *state = base;
    heap_mark_raw(marker, state->promise);
    heap_mark_raw(marker, state->iterator);
    heap_mark_boxed(marker, state->source);
    heap_mark_boxed(marker, state->target);
    heap_mark_boxed(marker, state->mapper);
    heap_mark_boxed(marker, state->this_arg);
    heap_mark_boxed(marker, state->error);
    break;
  }
  case HEAP_REGEXP: {
    const tsregexp *regexp = base;
    heap_mark_properties(marker, &regexp->object);
    heap_mark_raw(marker, regexp->pattern);
    heap_mark_raw(marker, regexp->source);
    break;
  }
  case HEAP_REGEXP_ITERATOR: {
    const tsregexp_iterator *iterator = base;
    heap_mark_properties(marker, &iterator->object);
    heap_mark_boxed(marker, iterator->matcher);
    heap_mark_raw(marker, iterator->input);
    break;
  }
  case HEAP_PROXY: {
    const tsproxy *proxy = base;
    heap_mark_properties(marker, &proxy->object);
    heap_mark_boxed(marker, proxy->target);
    heap_mark_boxed(marker, proxy->handler);
    break;
  }
  case HEAP_SYMBOL_REGISTRY: {
    const symbol_registry_entry *entry = base;
    heap_mark_raw(marker, entry->next);
    heap_mark_raw(marker, entry->name);
    heap_mark_boxed(marker, entry->symbol);
    break;
  }
  case HEAP_GENERATOR: {
    const tsgenerator *generator = base;
    heap_mark_properties(marker, &generator->object);
    heap_mark_frame_slots(marker, &generator->frame);
    break;
  }
  case HEAP_ASYNC_GENERATOR: {
    const tsasync_generator *generator = base;
    heap_mark_properties(marker, &generator->object);
    heap_mark_frame_slots(marker, &generator->frame);
    for (const tsasync_request *request = generator->first; request;
         request = request->next) {
      heap_mark_external(marker, sizeof *request);
      heap_mark_raw(marker, request->promise);
      heap_mark_boxed(marker, request->value);
    }
    break;
  }
  case HEAP_TIMER: {
    const tstimer *timer = base;
    heap_mark_raw(marker, timer->next);
    if (timer->native_timer)
      break; // The native wait list owns this timer's payload.
    heap_mark_properties(marker, &timer->object);
    heap_mark_boxed(marker, timer->callback);
    for (uint64_t i = 0; i < timer->count; ++i)
      heap_mark_boxed(marker, timer->args[i]);
    break;
  }
  case HEAP_PROMISE:
    heap_mark_promise(marker, base);
    break;
  case HEAP_RESOLVING:
    heap_mark_raw(marker, ((const tsresolving *)base)->promise);
    break;
  case HEAP_CAPABILITY:
    heap_mark_capability(marker, base);
    break;
  case HEAP_FINALLY: {
    const tsfinally *state = base;
    heap_mark_boxed(marker, state->callback);
    heap_mark_boxed(marker, state->constructor);
    break;
  }
  case HEAP_FINALLY_VALUE:
    heap_mark_boxed(marker, ((const tsfinally_value *)base)->value);
    break;
  case HEAP_COMBINE: {
    const tscombine *state = base;
    heap_mark_capability(marker, &state->cap);
    heap_mark_boxed(marker, state->values);
    break;
  }
  case HEAP_COMBINE_ELEMENT:
    heap_mark_raw(marker, ((const tscombine_element *)base)->state);
    break;
  }
}

static void heap_mark_roots(tsheap_marker *marker) {
#ifdef TSLLVM_HEAP_CENSUS
  census_start_sample();
#endif
  heap_visit_explicit_roots(&marker->index, heap_mark_root, marker);
  heap_mark_static_roots(marker);
  heap_mark_builtin_modules(marker);
  heap_mark_dispatch_roots(marker);
  // Objects and class layouts own individual shapes. The table and
  // transition cache do not keep those descriptors alive.
  heap_mark_raw(marker, shapes);
  heap_account_collection_table(marker, &weak_kept);
  heap_mark_collection_table(marker, &weak_kept, false);
  heap_account_collection_table(marker, &known_timer_ids);
  heap_mark_collection_table(marker, &known_timer_ids, true);
}

static void heap_mark_closure(tsheap_marker *marker) {
  enum { PREFETCH_DISTANCE = 8 };
  size_t scanned = 0;
  do {
    for (; scanned < marker->count; ++scanned) {
      if (marker->count - scanned > PREFETCH_DISTANCE)
        __builtin_prefetch(
            heap_slot_base(marker->work[scanned + PREFETCH_DISTANCE]));
      // Marking children may grow the worklist, so reload it each iteration.
      tsheap_slot slot = marker->work[scanned];
#ifdef TSLLVM_HEAP_CENSUS
      census_source_slot = slot.page->census_slots[slot.offset].site;
#endif
      heap_mark_children(marker, slot);
    }
#ifdef TSLLVM_HEAP_CENSUS
    census_source_slot = 0;
#endif
    heap_mark_ephemerons(marker);
  } while (scanned < marker->count);
}

static void heap_mark_dispose(tsheap_marker *marker, bool clear_marks) {
  if (clear_marks)
    for (size_t i = 0; i < marker->count; ++i)
      *heap_slot_layout(marker->work[i]) &= ~HEAP_MARKED;
  free(marker->work);
  free(marker->index.pages);
}

RT_INLINE tsheap_trace_stats heap_trace(bool native_roots) {
  tsheap_marker marker = {.index = heap_index()};
  heap_mark_roots(&marker);
#ifdef TSLLVM_NATIVE_STACK_ROOTS
  if (native_roots)
    marker.stats.native_roots_complete =
        heap_visit_native_roots(&marker.index, heap_mark_root, &marker);
#else
  (void)native_roots;
#endif
  heap_mark_closure(&marker);
  heap_mark_dispose(&marker, true);
  return marker.stats;
}

tsheap_trace_stats tsllvm_rt_heap_trace(void) { return heap_trace(true); }
