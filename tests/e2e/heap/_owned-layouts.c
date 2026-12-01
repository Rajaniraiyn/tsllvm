#define main tsllvm_runtime_main
#include "../../../runtime/tsllvm_rt.c"
#undef main

void tsjs_main(void) {}

int main(int argc, char **argv) {
  assert(argc == 2);
  tsv buffer = binary_new_buffer(TSV_NULL, 1024, 1024, false, false);
  tsv view =
      binary_new_view(TSV_NULL, TSV_HEAP_TYPED_ARRAY, buffer, 8, 4, BIN_UINT16);
  tsbuffer *backing = (tsbuffer *)as_object(buffer);
  uintptr_t backing_address = (uintptr_t)backing;
  backing->bytes[8] = 0x42;

  tsv owner = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsproperties *properties = &as_object(owner)->properties;
  for (unsigned i = 0; i < 32; ++i)
    define(as_object(owner), num_to_str(i), from_d(i), DATA_PROPERTY);
  tsstr *view_key = ascii("view");
  define(as_object(owner), view_key, view, DATA_PROPERTY);
  assert(properties->dictionary &&
         properties->slots != properties->inline_slots);

  tsheap_roots root;
  tsllvm_rt_heap_push_roots(&root, &owner, 1, HEAP_ROOT_BOXED);
  tsheap_marker marker = {.index = heap_index()};
  heap_mark_roots(&marker);
  heap_mark_closure(&marker);
  assert(marker.stats.opaque_allocations == 0);
  assert(marker.stats.external_bytes == 1024);
  heap_mark_dispose(&marker, true);
  assert(tsllvm_rt_heap_collect_explicit());
  assert(get_property(owner, view_key) == view);
  assert(backing->bytes[8] == 0x42);
  puts("dictionary and view retain their owned backing");

  tsv target = buffer_transfer(buffer, TSV_UNDEFINED, false);
  assert(target != TSV_EXCEPTION && backing->detached);
  assert(!backing->bytes);
  owner = target;
  assert(tsllvm_rt_heap_collect_explicit());
  tsheap_index index = heap_index();
  assert(!heap_lookup(&index, backing_address).page);
  assert(((tsbuffer *)as_object(target))->bytes[8] == 0x42);
  free(index.pages);
  tsllvm_rt_heap_pop_roots(&root);
  puts("transfer leaves one backing owner and releases the source");

  uint8_t foreign[] = {0x37, 0x42};
  tsv borrowed = binary_wrap_buffer(TSV_NULL, foreign, sizeof foreign,
                                    sizeof foreign, false, false, true);
  assert(((tsbuffer *)as_object(borrowed))->bytes == foreign);
  assert(tsllvm_rt_heap_collect_explicit());
  assert(foreign[1] == 0x42);
  puts("sweep preserves borrowed buffer storage");

  owner = ffi_new_library(from_str(ascii(argv[1])), false);
  assert(owner != TSV_EXCEPTION);
  tsllvm_rt_heap_push_roots(&root, &owner, 1, HEAP_ROOT_BOXED);
  tsheap_trace_stats stats;
  assert(heap_collect_published(&stats));
  assert(stats.external_bytes == sizeof(tsffi_resource));
  tsv path = get_property(owner, ascii("path"));
  assert(is_str(path) && str_eq(as_str(path), ascii(argv[1])));
  void *handle = dlopen(argv[1], RTLD_LAZY | RTLD_NOLOAD);
  assert(handle && dlclose(handle) == 0);
  tsllvm_rt_heap_pop_roots(&root);
  assert(heap_collect_published(&stats));
  assert(stats.external_bytes == 0);
  assert(!dlopen(argv[1], RTLD_LAZY | RTLD_NOLOAD));
  puts("live libraries retain their native handle and sweep closes dead ones");
}
