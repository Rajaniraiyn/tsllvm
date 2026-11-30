// The default isolate owns two admission classes. Promise reactions and
// queueMicrotask share the same FIFO. A checkpoint admits nextTick separately.
typedef struct tsjob tsjob;
struct tsjob {
  tsjob *next;
  tsrealm *realm;
  void (*run)(tsjob *);
};

typedef struct {
  tsjob *first, *last;
} tsjobs;

static tsjobs microtasks, next_ticks;

static void enqueue_job(tsjobs *queue, tsjob *job) {
  job->next = NULL;
  if (!job->realm)
    job->realm = active_realm;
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
    tsrealm *saved = active_realm;
    active_realm = job->realm;
    job->run(job);
    active_realm = saved;
  }
}
