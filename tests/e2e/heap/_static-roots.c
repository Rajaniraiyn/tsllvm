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
  tsv other_host = test262_create_realm(TSV_UNDEFINED, TSV_UNDEFINED, NULL, 0,
                                        TSV_UNDEFINED);
  tsv other_global = get_property(other_host, ascii("global"));
  assert(is_object(other_global) && other_global != global);
  tsv other_object = get_property(other_global, ascii("Object"));
  assert(is_function(other_object));
  tsv array = get_property(other_global, ascii("Array"));
  tsv other_array_proto = get_property(array, key_prototype());
  tsv array_to_string = get_property(other_array_proto, key_tostring());
  tsv i8_array = get_property(other_global, ascii("Int8Array"));
  tsv i8_prototype = get_property(i8_array, key_prototype());
  assert(is_function(array_to_string));
  assert(get_property(i8_prototype, key_tostring()) == array_to_string);
  tsrealm *other_realm = primary_realm.next;
  assert(other_realm && other_realm->state_realm_global == other_global);
  active_realm = other_realm;
  tsstr *binding = ascii("realm binding");
  tsv binding_value = object_new(object_prototype, TSV_HEAP_OBJECT);
  tsv declaration[] = {from_str(binding), TSV_FALSE};
  assert(script_declare_lexical(declaration, 2) == TSV_UNDEFINED);
  find_realm_lexical(binding)->value = binding_value;
  active_realm = &primary_realm;

  tsllvm_rt_module_allocate(1);
  tsllvm_rt_module_define(0, NULL, NULL, 0, 1, 0);
  tsv origin = object_new(object_prototype, TSV_HEAP_OBJECT);
  tsllvm_rt_cjs_install_parent(origin);
  module_records[0].require_origin = origin;
  tsv warning_prototype = cjs_cycle_prototype();

  assert(tsllvm_rt_heap_collect_explicit());
  tsheap_index index = heap_index();
  assert(heap_lookup(&index, heap_unbox_root(global)).page);
  assert(heap_lookup(&index, heap_unbox_root(other_global)).page);
  assert(heap_lookup(&index, heap_unbox_root(binding_value)).page);
  assert(get_property(other_global, ascii("Object")) == other_object);
  active_realm = other_realm;
  assert(find_realm_lexical(binding)->value == binding_value);
  active_realm = &primary_realm;
  assert(heap_lookup(&index, heap_unbox_root(symbol)).page);
  assert(heap_lookup(&index, heap_unbox_root(module)).page);
  assert(!heap_lookup(&index, (uintptr_t)iterator).page);
  assert(well_known_iterator() == iterator);
  assert(heap_lookup(&index, heap_unbox_root(origin)).page);
  assert(heap_lookup(&index, heap_unbox_root(warning_prototype)).page);
  free(index.pages);

  tsv reused =
      symbol_for(TSV_UNDEFINED, TSV_UNDEFINED, &name, 1, TSV_UNDEFINED);
  assert(reused == symbol && tsllvm_rt_builtin_module(0) == module);
  puts("realm, symbol registry, and built-in module identities survive");
  assert(tsllvm_rt_module_require_origin(0) == origin);
  assert(get_property(origin, ascii("parent")) == TSV_UNDEFINED);
  assert(cjs_cycle_prototype() == warning_prototype);
  puts("native modules retain CommonJS origins and warning prototypes");
}
