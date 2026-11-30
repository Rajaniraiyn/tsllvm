#define main tsllvm_runtime_main
#include "../../../runtime/tsllvm_rt.c"
#undef main

void tsjs_main(void) {}

static unsigned calls;

static tsv observe_cleanup(tsv self, tsv receiver, const tsv *args, uint64_t n,
                           tsv new_target) {
  (void)self;
  (void)new_target;
  assert(receiver == TSV_UNDEFINED && n == 1);
  assert(tsllvm_rt_heap_collect_explicit());
  assert(str_eq(as_str(args[0]), ascii("surviving holdings")));
  ++calls;
  return TSV_UNDEFINED;
}

static tsv make_registry(void) {
  tsv registry = collection_new(COLLECTION_FINALIZATION_REGISTRY, TSV_NULL);
  as_collection(registry)->data.registry.cleanup =
      tsllvm_rt_closure(observe_cleanup, TSV_UNDEFINED, TSV_UNDEFINED, 1, 0, 0);
  return registry;
}

int main(void) {
  tsv registry = make_registry();
  tsv retained_token = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsv roots[] = {registry, retained_token};
  tsheap_roots range;
  tsllvm_rt_heap_push_roots(&range, roots, 2, HEAP_ROOT_BOXED);

  tsv deliver[] = {object_new(TSV_NULL, TSV_HEAP_OBJECT),
                   from_str(ascii("surviving holdings")),
                   object_new(TSV_NULL, TSV_HEAP_OBJECT)};
  tsv cancel[] = {object_new(TSV_NULL, TSV_HEAP_OBJECT),
                  from_str(ascii("cancelled holdings")), retained_token};
  assert(finalization_register(TSV_UNDEFINED, registry, deliver, 3,
                               TSV_UNDEFINED) == TSV_UNDEFINED);
  assert(finalization_register(TSV_UNDEFINED, registry, cancel, 3,
                               TSV_UNDEFINED) == TSV_UNDEFINED);
  assert(tsllvm_rt_heap_collect_explicit());
  assert(!calls && finalization_jobs.first && timer_refs == 0);
  assert(finalization_unregister(TSV_UNDEFINED, registry, &retained_token, 1,
                                 TSV_UNDEFINED) == TSV_TRUE);
  assert(as_collection(registry)->data.registry.cleared->token ==
         TSV_UNDEFINED);
  timer_loop();
  assert(calls == 1 && !finalization_jobs.first);
  puts("cleanup runs on the foreground dispatcher with rooted holdings");

  tsv discarded = make_registry();
  roots[0] = discarded;
  tsv again[] = {object_new(TSV_NULL, TSV_HEAP_OBJECT), TSV_TRUE};
  assert(finalization_register(TSV_UNDEFINED, discarded, again, 2,
                               TSV_UNDEFINED) == TSV_UNDEFINED);
  assert(tsllvm_rt_heap_collect_explicit() && finalization_jobs.first);
  roots[0] = TSV_UNDEFINED;
  assert(tsllvm_rt_heap_collect_explicit() && !finalization_jobs.first);
  assert(calls == 1);
  puts("unreachable registry does not keep its cleanup job");
  tsllvm_rt_heap_pop_roots(&range);
}
