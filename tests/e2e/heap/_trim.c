#define main tsllvm_runtime_main
#include "../../../runtime/tsllvm_rt.c"
#undef main

void tsjs_main(void) {}

#ifdef __GLIBC__
static unsigned trims;

int __wrap_malloc_trim(size_t pad) {
  assert(pad == 0);
  ++trims;
  return 0;
}
#endif

int main(void) {
#ifdef __GLIBC__
  tsv root = from_str(str_alloc(8));
  tsheap_roots range;
  tsllvm_rt_heap_push_roots(&range, &root, 1, HEAP_ROOT_BOXED);

  str_alloc(8);
  assert(tsllvm_rt_heap_collect_explicit());
  assert(trims == 0);

  str_alloc(4096);
  str_alloc(4096);
  assert(tsllvm_rt_heap_collect_explicit());
  assert(trims == 1);
  assert(tsllvm_rt_heap_collect_explicit());
  assert(trims == 1);

  tsllvm_rt_heap_pop_roots(&range);
#endif
  puts("heap trim follows span reclamation");
}
