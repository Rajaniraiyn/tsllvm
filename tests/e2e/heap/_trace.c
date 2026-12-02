#include "_runtime-probe.h"

void tsjs_main(void) {}

static bool marked(const tsheap_marker *marker, tsv value) {
  tsheap_slot slot = heap_lookup(&marker->index, heap_unbox_root(value));
  assert(slot.page);
  return (*heap_slot_layout(slot) & HEAP_MARKED) != 0;
}

static void check_shape_reclamation(void) {
  tsv live = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsstr *kept = ascii("kept");
  define(as_object(live), kept, TSV_TRUE, DATA_PROPERTY);
  uint32_t live_id = as_object(live)->header.shape_id;
  tsheap_roots root;
  tsllvm_rt_heap_push_roots(&root, &live, 1, HEAP_ROOT_BOXED);

  tsv first = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  define(as_object(first), ascii("only on first"), TSV_TRUE, DATA_PROPERTY);
  uint32_t old_id = as_object(first)->header.shape_id;
  uint64_t cache = property_plan(as_object(first), 0);
  assert(tsllvm_rt_heap_collect_explicit());

  tsv second = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  define(as_object(second), ascii("only on second"), TSV_FALSE, DATA_PROPERTY);
  uint32_t new_id = as_object(second)->header.shape_id;
  assert(shape_slot(new_id) == shape_slot(old_id) && new_id != old_id);
  assert(!property_plan_matches(as_object(second), cache));
  puts("recycled shape slots reject stale inline cache guards");

  for (unsigned i = 0; i < 4000; ++i) {
    tsv object = object_new(TSV_NULL, TSV_HEAP_OBJECT);
    define(as_object(object), num_to_str(i), TSV_TRUE, DATA_PROPERTY);
    if (i % 100 == 99)
      assert(tsllvm_rt_heap_collect_explicit());
  }
  assert(shape_capacity <= 128);
  assert(as_object(live)->header.shape_id == live_id);
  assert(get_property(live, kept) == TSV_TRUE);
  tsllvm_rt_heap_pop_roots(&root);
  puts("temporary dynamic keys leave the shape table bounded");
}

static void check_shape_growth(void) {
  tsv roots[] = {object_new(TSV_NULL, TSV_HEAP_OBJECT),
                 object_new(TSV_NULL, TSV_HEAP_OBJECT),
                 object_new(TSV_NULL, TSV_HEAP_OBJECT),
                 object_new(TSV_NULL, TSV_HEAP_OBJECT)};
  tsheap_roots range;
  tsllvm_rt_heap_push_roots(&range, roots, 4, HEAP_ROOT_BOXED);
  tsstr *first = ascii("first field"), *second = ascii("second field");
  for (size_t i = 0; i < 4; i++)
    define(as_object(roots[i]), first, from_d(1), DATA_PROPERTY);
  tsshape *parent = shape_of(as_object(roots[3]));
  define(as_object(roots[0]), first, from_d(1.5), DATA_PROPERTY);
  define(as_object(roots[1]), second, TSV_TRUE, DATA_PROPERTY);
  define(as_object(roots[2]), second, TSV_FALSE, DATA_PROPERTY);
  tsshape *child = shape_of(as_object(roots[1]));
  assert(child == shape_of(as_object(roots[2])) && child->count == 2);
  assert(child->sibling == shape_of(as_object(roots[0])));
  roots[0] = TSV_UNDEFINED;
  assert(tsllvm_rt_heap_collect_explicit());
  assert(parent->transitions == child && !child->sibling);
  assert(get_property(roots[1], first) == from_d(1));
  assert(get_property(roots[2], second) == TSV_FALSE);

  for (uint32_t i = 2; i < SHAPE_LIMIT; i++)
    define(as_object(roots[1]), num_to_str(i), from_d(i), DATA_PROPERTY);
  assert(shape_of(as_object(roots[1]))->count == SHAPE_LIMIT);
  tsstr *overflow = ascii("overflow");
  define(as_object(roots[1]), overflow, TSV_TRUE, DATA_PROPERTY);
  assert(as_object(roots[1])->header.shape_id == DICTIONARY_SHAPE);
  assert(tsllvm_rt_object_delete(roots[2], from_str(first), 0) == TSV_TRUE);
  assert(as_object(roots[2])->header.shape_id == DICTIONARY_SHAPE);
  define(as_object(roots[2]), first, TSV_NULL, DATA_PROPERTY);
  assert(tsllvm_rt_heap_collect_explicit());
  assert(get_property(roots[1], overflow) == TSV_TRUE);
  assert(get_property(roots[2], first) == TSV_NULL);
  assert(get_property(roots[2], second) == TSV_FALSE);
  tsllvm_rt_heap_pop_roots(&range);
  puts("shape transitions grow, prune and survive dictionary conversion");
}

int main(void) {
  check_shape_reclamation();
  check_shape_growth();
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
