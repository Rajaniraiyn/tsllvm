#define main tsllvm_runtime_main
#include "../../../runtime/tsllvm_rt.c"
#undef main

void tsjs_main(void) {}

static bool marked(const tsheap_marker *marker, tsv value) {
  tsheap_slot slot = heap_lookup(&marker->index, heap_unbox_root(value));
  assert(slot.page);
  return (*heap_slot_layout(slot) & HEAP_MARKED) != 0;
}

int main(void) {
  tsv owner = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsv cycle = object_new(owner, TSV_HEAP_OBJECT);
  tsv vector = array_new(TSV_NULL, 0);
  tsv numeric = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsv discarded = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsv name = from_str(ascii("captured"));
  tsv function = tsllvm_rt_closure(NULL, name, TSV_UNDEFINED, 0, 0, 2);
  tsv *cell = tsllvm_rt_cell(cycle);
  tsllvm_rt_capture_set_ref(function, 0, cell);
  tsllvm_rt_capture_set_value(function, 1, owner);

  tsstr *retain_key = ascii("retain");
  tsstr *number_key = ascii("number");
  define(as_object(owner), retain_key, vector, DATA_PROPERTY);
  define(as_object(owner), number_key, from_d(1.25), DATA_PROPERTY);
  // A double can have the same raw bits as a heap address. Its field
  // descriptor must keep those bits out of the graph.
  as_object(owner)->properties.slots[own_index(as_object(owner), number_key)] =
      (uintptr_t)as_object(numeric);

  tsarray *array = (tsarray *)as_object(vector);
  element_define(array, NULL, 0, function);
  element_define(array, NULL, 1, discarded);
  element_define(array, NULL, 2, owner);
  element_delete(array, 1);

  tsheap_marker marker = {.index = heap_index()};
  heap_mark_boxed(&marker, owner);
  heap_mark_closure(&marker);
  assert(marked(&marker, vector) && marked(&marker, function));
  assert(marked(&marker, cycle) && marked(&marker, name));
  assert(!marked(&marker, numeric) && !marked(&marker, discarded));
  assert(marker.stats.opaque_allocations == 0);
  puts("fields, captures, and present elements");
  heap_mark_dispose(&marker, true);

  void *opaque = heap_alloc_layout(8, HEAP_OPAQUE);
  marker = (tsheap_marker){.index = heap_index()};
  assert(!marked(&marker, owner) && !marked(&marker, function));
  heap_mark_raw(&marker, opaque);
  heap_mark_closure(&marker);
  assert(marker.stats.opaque_allocations == 1);
  puts("mark reset and opaque coverage");
  heap_mark_dispose(&marker, true);
}
