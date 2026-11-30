// Included after host exception and checkpoint handling. The collector
// queues work here, and only the foreground dispatcher invokes callbacks.
typedef struct {
  tsjob job;
  tscollection *registry;
} tsfinalization_job;

static void enqueue_finalization(tscollection *registry);

static void run_finalization_job(tsjob *job) {
  tscollection *registry = ((tsfinalization_job *)job)->registry;
  free(job);
  registry->data.registry.scheduled = false;
  registry->data.registry.active = true;

  tsv roots[] = {collection_object_value(&registry->object), TSV_UNDEFINED};
  tsheap_roots range;
  tsllvm_rt_heap_push_roots(&range, roots, 2, HEAP_ROOT_BOXED);
  while (registry->data.registry.cleared) {
    tsfinalization_cell *cell = registry->data.registry.cleared;
    registry->data.registry.cleared = cell->next;
    roots[1] = cell->holdings;
    free(cell);
    tsv result =
        call_js(registry->data.registry.cleanup, TSV_UNDEFINED, &roots[1], 1);
    if (result == TSV_EXCEPTION) {
      host_uncaught(tsllvm_rt_take_exception(), false);
      break;
    }
  }
  registry->data.registry.active = false;
  enqueue_finalization(registry);
  tsllvm_rt_heap_pop_roots(&range);
}

static void enqueue_finalization(tscollection *registry) {
  if (!registry->data.registry.cleared || registry->data.registry.scheduled ||
      registry->data.registry.active)
    return;
  tsfinalization_job *job = xrealloc(NULL, sizeof *job);
  *job = (tsfinalization_job){
      .job = {.run = run_finalization_job, .kind = JOB_FINALIZATION},
      .registry = registry};
  registry->data.registry.scheduled = true;
  enqueue_job(&finalization_jobs, &job->job);
}

static void finalization_turn(void) {
  tsjob *job = take_job(&finalization_jobs);
  run_job(job);
  checkpoint(false);
}
