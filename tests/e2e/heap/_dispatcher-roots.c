#define main tsllvm_runtime_main
#include "../../../runtime/tsllvm_rt.c"
#undef main

void tsjs_main(void) {}

static unsigned delivered;

static tsv observe(tsv self, tsv receiver, const tsv *args, uint64_t count,
                   tsv new_target) {
  (void)self;
  (void)receiver;
  (void)new_target;
  assert(count == 1 && is_str(args[0]));
  assert(str_eq(as_str(args[0]), ascii("owned by the queue")));
  ++delivered;
  return TSV_UNDEFINED;
}

int main(void) {
  tsv callback = native(observe, "observe", 1);
  tsv value = from_str(ascii("owned by the queue"));
  enqueue_callback(&microtasks, callback, &value, 1);
  tsv args[] = {callback, value};
  tsv immediate = register_timer(args, 2, true, false);
  assert(is_object(immediate));
  assert(tsllvm_rt_heap_collect_explicit());
  assert(delivered == 0);
  checkpoint(false);
  run_immediates();
  assert(delivered == 2);
  puts("queued callbacks keep arguments alive until admission");

  assert(tsllvm_rt_heap_collect_explicit());
  assert(!microtasks.first && !immediate_head && !heap_pages);
  puts("finished callbacks release their payloads");
}
