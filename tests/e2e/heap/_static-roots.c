#define main tsllvm_runtime_main
#include "../../../runtime/tsllvm_rt.c"
#undef main

void tsjs_main(void) {}

int main(void) {
  tsv global = tsllvm_rt_realm_global();
  assert(is_object(global));
  tsv name = from_str(ascii("registered name"));
  tsv symbol =
      symbol_for(TSV_UNDEFINED, TSV_UNDEFINED, &name, 1, TSV_UNDEFINED);
  tsv module = tsllvm_rt_builtin_module(0);
  tsstr *iterator = well_known_iterator();

  assert(tsllvm_rt_heap_collect_explicit());
  tsheap_index index = heap_index();
  assert(heap_lookup(&index, heap_unbox_root(global)).page);
  assert(heap_lookup(&index, heap_unbox_root(symbol)).page);
  assert(heap_lookup(&index, heap_unbox_root(module)).page);
  assert(!heap_lookup(&index, (uintptr_t)iterator).page);
  assert(well_known_iterator() == iterator);
  free(index.pages);

  tsv reused =
      symbol_for(TSV_UNDEFINED, TSV_UNDEFINED, &name, 1, TSV_UNDEFINED);
  assert(reused == symbol && tsllvm_rt_builtin_module(0) == module);
  puts("realm, symbol registry, and built-in module identities survive");
}
