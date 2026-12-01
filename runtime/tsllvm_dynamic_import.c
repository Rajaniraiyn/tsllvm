// Closed-world modules skip filesystem retrieval. The loader still enters the
// Promise queue at the oracle's link, instantiate, evaluate and delivery edges.
typedef struct {
  tsjob job;
  tspromise *result;
  tsmodule_entry evaluate, namespace_entry;
  tsv value;
  unsigned link_jobs, stage;
  bool rejected, esm;
} tsimport_job;

enum {
  IMPORT_EVALUATE,
  IMPORT_EVALUATED,
  IMPORT_NAMESPACE,
  IMPORT_ADOPT,
  IMPORT_FORWARD,
  IMPORT_SETTLE
};

static void run_import(tsjob *);

static void enqueue_import(tsimport_job *job) {
  enqueue_job(&microtasks, &job->job);
}

static void import_namespace_delivery(void *target, bool rejected, tsv value) {
  tsimport_job *job = target;
  job->value = value;
  job->rejected = rejected;
  // Delivering the inner Promise has already consumed the adoption job.
  job->stage = IMPORT_FORWARD;
  enqueue_import(job);
}

static void import_evaluation_delivery(void *target, bool rejected, tsv value) {
  tsimport_job *job = target;
  job->rejected = rejected;
  job->value = value;
  job->stage = IMPORT_NAMESPACE;
  enqueue_import(job);
}

static void run_import(tsjob *entry) {
  tsimport_job *job = (tsimport_job *)entry;
  if (job->link_jobs) {
    --job->link_jobs;
    enqueue_import(job);
    return;
  }
  switch (job->stage++) {
  case IMPORT_EVALUATE:
    if (job->esm) {
      tspromise *evaluation = as_promise(job->evaluate());
      subscribe(evaluation, DELIVER_IMPORT, import_evaluation_delivery, job);
      return;
    }
    if (job->evaluate && job->evaluate() == TSV_EXCEPTION) {
      job->rejected = true;
      job->value = tsllvm_rt_take_exception();
    }
    break;
  case IMPORT_NAMESPACE:
    if (!job->rejected) {
      tsv value = job->namespace_entry();
      tspromise *inner = new_promise(promise_prototype);
      if (value == TSV_EXCEPTION)
        settle(inner, true, tsllvm_rt_take_exception());
      else
        resolve_promise(inner, value);
      // The import wrapper adopts the loader result on distinct jobs.
      subscribe(inner, DELIVER_IMPORT, import_namespace_delivery, job);
      return;
    }
    break;
  case IMPORT_SETTLE:
    if (job->rejected)
      settle(job->result, true, job->value);
    else
      resolve_promise(job->result, job->value);
    free(job);
    return;
  default:
    break;
  }
  enqueue_import(job);
}

static tsv start_import(tsmodule_entry evaluate, tsmodule_entry namespace_entry,
                        unsigned link_jobs, bool rejected, tsv value,
                        bool esm) {
  init_promise();
  tspromise *result = new_promise(promise_prototype);
  tsimport_job *job = heap_alloc_external(sizeof *job);
  *job = (tsimport_job){.job = {.run = run_import, .kind = JOB_IMPORT},
                        .result = result,
                        .evaluate = evaluate,
                        .namespace_entry = namespace_entry,
                        .link_jobs = link_jobs,
                        .value = value,
                        .rejected = rejected,
                        .esm = esm};
  enqueue_import(job);
  return boxed_object(result);
}

tsv tsllvm_rt_import_string(tsv value) {
  tsstr *specifier = to_string(value);
  return specifier ? from_str(specifier) : TSV_EXCEPTION;
}

tsv tsllvm_rt_async_rejected(tsv reason) {
  init_promise();
  tspromise *result = new_promise(promise_prototype);
  settle(result, true, reason);
  return boxed_object(result);
}

tsv tsllvm_rt_import_module(tsmodule_entry evaluate,
                            tsmodule_entry namespace_entry, const tsv *status,
                            uint64_t depth) {
  unsigned link_jobs = truthy(*status) ? 1 : 4 + 2 * depth;
  return start_import(evaluate, namespace_entry, link_jobs, false,
                      TSV_UNDEFINED, false);
}

tsv tsllvm_rt_module_import(uint64_t id, tsmodule_entry evaluate,
                            tsmodule_entry namespace_entry, uint64_t depth) {
  unsigned link_jobs = esm_import_started(id) ? 1 : 4 + 2 * depth;
  return start_import(evaluate, namespace_entry, link_jobs, false,
                      TSV_UNDEFINED, true);
}

tsv tsllvm_rt_import_builtin(tsmodule_entry namespace_entry, tsv initialized) {
  bool rejected = initialized == TSV_EXCEPTION;
  tsv reason = rejected ? tsllvm_rt_take_exception() : TSV_UNDEFINED;
  return start_import(NULL, namespace_entry, 4, rejected, reason, false);
}

tsv tsllvm_rt_import_missing(tsv specifier, tsv importer) {
  PROPERTY_ERROR(ascii("Cannot find module '"), as_str(specifier),
                 ascii("' imported from "), as_str(importer));
  tsv error = tsllvm_rt_take_exception();
  define(as_object(error), key_name(), from_str(ascii("Error")),
         WRITABLE | CONFIGURABLE);
  define(as_object(error), ascii("code"),
         from_str(ascii("ERR_MODULE_NOT_FOUND")), DATA_PROPERTY);
  return start_import(NULL, NULL, 1, true, error, false);
}
