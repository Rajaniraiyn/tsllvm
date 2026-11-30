// The default isolate owns two admission classes. Promise reactions and
// queueMicrotask share the same FIFO. A checkpoint admits nextTick separately.
typedef struct tsjob tsjob;
struct tsjob {
  tsjob *next;
  void (*run)(tsjob *);
};

typedef struct {
  tsjob *first, *last;
} tsjobs;

static tsjobs microtasks, next_ticks;

static void enqueue_job(tsjobs *queue, tsjob *job) {
  job->next = NULL;
  if (queue->last)
    queue->last->next = job;
  else
    queue->first = job;
  queue->last = job;
}

static void drain_jobs(tsjobs *queue) {
  while (queue->first) {
    tsjob *job = queue->first;
    queue->first = job->next;
    if (!queue->first)
      queue->last = NULL;
    job->run(job);
  }
}

static tsv call_js(tsv fn, tsv receiver, const tsv *args, uint64_t count) {
  return as_function(fn)->code(fn, receiver, args, count, TSV_UNDEFINED);
}
