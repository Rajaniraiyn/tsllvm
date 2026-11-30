#define main tsllvm_runtime_main
#include "../../../runtime/tsllvm_rt.c"
#undef main

void tsjs_main(void) {}

static bool allocated(const tsheap_index *index, uintptr_t address) {
  return heap_lookup(index, address).page != NULL;
}

int main(void) {
  static const uint8_t edges[] = {TSLLVM_EDGE_BOXED, TSLLVM_EDGE_RAW,
                                  TSLLVM_EDGE_NONE, TSLLVM_FRAME_EDGE_END};
  tsv closure = tsllvm_rt_closure(NULL, TSV_UNDEFINED, TSV_UNDEFINED, 0, 0, 0);
  tsv owner = tsllvm_rt_frame_create(closure, NULL, 3, edges);
  tsresume_frame *frame = tsllvm_rt_frame_ref(owner);
  tsstr *label = ascii("box");
  tscell *cell = tsllvm_rt_cell(from_str(ascii("cell")));
  uintptr_t scalar = (uintptr_t)ascii("scalar");
  tsllvm_rt_frame_store(frame, 0, from_str(label));
  tsllvm_rt_frame_store(frame, 1, (uintptr_t)cell);
  tsllvm_rt_frame_store(frame, 2, scalar);
  uintptr_t boxed = (uintptr_t)label, raw = (uintptr_t)cell;

  tsheap_roots root;
  tsllvm_rt_heap_push_roots(&root, &owner, 1, HEAP_ROOT_BOXED);
  assert(tsllvm_rt_heap_collect_explicit());
  tsheap_index index = heap_index();
  assert(allocated(&index, boxed) && allocated(&index, raw));
  assert(!allocated(&index, scalar));
  free(index.pages);
  puts("suspended spills trace boxed values and aliases only");

  frame->state = FRAME_COMPLETED;
  assert(tsllvm_rt_heap_collect_explicit());
  index = heap_index();
  assert(!allocated(&index, boxed) && !allocated(&index, raw));
  free(index.pages);
  tsllvm_rt_heap_pop_roots(&root);
  puts("completed frames release their spills");
}
