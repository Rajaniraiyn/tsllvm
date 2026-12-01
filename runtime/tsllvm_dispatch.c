// Promise reactions and queueMicrotask share one FIFO. Checkpoints admit
// nextTick separately. Finalization uses the foreground admission phase.
typedef struct tsjob tsjob;
typedef enum {
  JOB_REACTION,
  JOB_ADOPTION,
  JOB_CALLBACK,
  JOB_WARNING,
  JOB_IMPORT,
  JOB_FINALIZATION,
  JOB_ATOMICS_NOTIFY,
} tsjob_kind;

struct tsjob {
  tsjob *next;
  tsrealm *realm;
  void (*run)(tsjob *);
  tsjob_kind kind;
};

typedef struct {
  tsjob *first, *last;
} tsjobs;

static tsjobs microtasks, next_ticks, finalization_jobs, foreground_jobs;

static void append_job(tsjobs *queue, tsjob *job) {
  job->next = NULL;
  if (queue->last)
    queue->last->next = job;
  else
    queue->first = job;
  queue->last = job;
}

static void enqueue_job(tsjobs *queue, tsjob *job) {
  if (RT_LINKED(TSLLVM_LINK_REALMS) && !job->realm)
    job->realm = capture_realm();
  append_job(queue, job);
}

static tsjob *take_job(tsjobs *queue) {
  tsjob *job = queue->first;
  if (job) {
    queue->first = job->next;
    if (!queue->first)
      queue->last = NULL;
  }
  return job;
}

static void run_job(tsjob *job) {
  tsrealm *saved = enter_realm(job->realm);
  job->run(job);
  leave_realm(saved);
}

static void drain_jobs(tsjobs *queue) {
  tsjob *job;
  while ((job = take_job(queue)))
    run_job(job);
}
