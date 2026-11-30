// Included by the collection runtime. Targets stay strong until the host's
// microtask checkpoint finishes, including an empty checkpoint.
#ifndef TSLLVM_CONSOLE_COMPILER
static tsordered_table weak_kept = {.order.previous = &weak_kept.order};

static void weak_keep_during_job(tsv target) {
  if (target != TSV_UNDEFINED)
    collection_put(&weak_kept, target, TSV_UNDEFINED);
}

static void weak_clear_kept(void) {
  if (weak_kept.count)
    collection_clear(&weak_kept);
}
#else
static void weak_keep_during_job(tsv target) { (void)target; }
#endif
