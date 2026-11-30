#define main tsllvm_runtime_main
#include "../../../runtime/tsllvm_rt.c"
#undef main

void tsjs_main(void) {}

int main(void) {
  tsv key = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsv middle = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsv payload = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsv unreachable = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsv first = collection_new(COLLECTION_WEAK_MAP, TSV_NULL);
  tsv second = collection_new(COLLECTION_WEAK_MAP, TSV_NULL);
  tsv set = collection_new(COLLECTION_WEAK_SET, TSV_NULL);
  tsordered_table *a = &as_collection(first)->data.table;
  tsordered_table *b = &as_collection(second)->data.table;
  tsordered_table *members = &as_collection(set)->data.table;
  collection_put(a, key, middle);
  collection_put(b, middle, payload);
  collection_put(a, unreachable, unreachable);
  collection_put(members, unreachable, TSV_UNDEFINED);

  tsv target = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsv weak = collection_constructor(COLLECTION_WEAK_REF, TSV_NULL, &target, 1,
                                    TSV_NULL);
  tsv map = collection_new(COLLECTION_MAP, TSV_NULL);
  tscollection *source = as_collection(map);
  collection_make_iterator(source, COLLECTION_KEYS, NULL);
  assert(source->data.table.order.cursors);
  collection_put(&source->data.table, from_d(1), from_d(2));
  tsiterator_record *record =
      heap_alloc_layout(sizeof *record, HEAP_ITERATOR_RECORD);
  *record = (tsiterator_record){.collection = map};
  tscollection_entry *anchor = advance_collection_iterator(record);
  assert(anchor && anchor->cursors == &record->cursor);

  tsv roots[] = {key, second, first, set, weak, map};
  tsheap_roots range;
  tsllvm_rt_heap_push_roots(&range, roots, 6, HEAP_ROOT_BOXED);
  assert(tsllvm_rt_heap_collect_explicit());
  assert(a->count == 1 && b->count == 1 && members->count == 0);
  assert(collection_find(b, middle)->value == payload);
  assert(!source->data.table.order.cursors);
  assert(!anchor->cursors);
  puts("parked iterator record detached before sweep");
  assert(weak_ref_deref(TSV_UNDEFINED, weak, NULL, 0, TSV_UNDEFINED) == target);
  puts("ephemeron fixed point, weak entries, and retired cursor");

  checkpoint(false);
  assert(tsllvm_rt_heap_collect_explicit());
  assert(weak_ref_deref(TSV_UNDEFINED, weak, NULL, 0, TSV_UNDEFINED) ==
         TSV_UNDEFINED);
  roots[0] = TSV_UNDEFINED;
  assert(tsllvm_rt_heap_collect_explicit());
  assert(a->count == 0 && b->count == 0);
  puts("kept target expires at the host checkpoint");
  tsllvm_rt_heap_pop_roots(&range);

  tsstr *pattern = ascii("a/b");
  tsv regexp = rx_new(NULL, pattern, 0, 0, 0, 0, NULL, TSV_NULL);
  tsstr *source_text = as_regexp(regexp)->source;
  assert(pattern != source_text);
  tsllvm_rt_heap_push_roots(&range, &regexp, 1, HEAP_ROOT_BOXED);
  assert(tsllvm_rt_heap_collect_explicit());
  tsheap_index index = heap_index();
  assert(heap_lookup(&index, (uintptr_t)pattern).page);
  assert(heap_lookup(&index, (uintptr_t)source_text).page);
  free(index.pages);
  tsllvm_rt_heap_pop_roots(&range);
  puts("RegExp retains both its pattern and escaped source");
}
