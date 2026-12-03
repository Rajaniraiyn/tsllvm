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
  JOB_STDIO_CALLBACKS,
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

static void run_job_callback(tsjob *job, void (*callback)(tsjob *)) {
  tsrealm *saved = enter_realm(job->realm);
  callback(job);
  leave_realm(saved);
}

static void run_job(tsjob *job) { run_job_callback(job, job->run); }

static void drain_jobs(tsjobs *queue) {
  tsjob *job;
  while ((job = take_job(queue)))
    run_job(job);
}

// The dispatcher owns each request from submission until it harvests the
// provider's terminal record. The provider may only publish native results.
typedef struct tshost_request tshost_request;
struct tshost_request {
  tsjob completion;
  tshost_request *pending_next, **pending_link;
  uint64_t generation;
  const tsv *retained;
  size_t retained_count;
  void (*cancel_provider)(tshost_request *);
  void (*cancel_delivery)(tsjob *);
};

static tshost_request *host_pending_requests;
static uint64_t host_request_refs, host_request_generation;

static void host_track_request(tshost_request *request, const tsv *retained,
                               size_t retained_count,
                               void (*cancel_provider)(tshost_request *)) {
  request->completion.realm = capture_realm();
  request->generation = ++host_request_generation;
  request->retained = retained;
  request->retained_count = retained_count;
  request->cancel_provider = cancel_provider;
  request->cancel_delivery = NULL;
  request->pending_next = host_pending_requests;
  request->pending_link = &host_pending_requests;
  if (host_pending_requests)
    host_pending_requests->pending_link = &request->pending_next;
  host_pending_requests = request;
  ++host_request_refs;
}

// The owner can redirect a terminal delivery while the provider still holds
// native storage. A provider that cannot interrupt the operation completes it.
RT_HIDDEN bool tsllvm_host_cancel_request(uint64_t generation,
                                          void (*deliver)(tsjob *)) {
  tshost_request *request = host_pending_requests;
  while (request && request->generation != generation)
    request = request->pending_next;
  if (!deliver || !request || request->cancel_delivery)
    return false;
  request->cancel_delivery = deliver;
  if (request->cancel_provider)
    request->cancel_provider(request);
  return true;
}

static void host_deliver_request(tsjob *completion) {
  tshost_request *request = (tshost_request *)completion;
  *request->pending_link = request->pending_next;
  if (request->pending_next)
    request->pending_next->pending_link = request->pending_link;
  request->pending_link = NULL;
  --host_request_refs;

  // Delivery can resubmit the same storage or free it. Keep its managed
  // payloads visible during delivery, independently of the pending list.
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, request->retained, request->retained_count,
                            HEAP_ROOT_BOXED);
  if (request->cancel_delivery)
    run_job_callback(completion, request->cancel_delivery);
  else
    run_job(completion);
  tsllvm_rt_heap_pop_roots(&roots);
}
