// Bounded native workers for blocking operations. The worker owns only native
// request storage. The dispatcher alone interprets the completed JS payload.
#include <poll.h>
#include <pthread.h>
#ifdef __linux__
#include <sys/eventfd.h>
#endif

typedef struct tsworker_request tsworker_request;
struct tsworker_request {
  tsjob completion;
  tsworker_request *waiting;
  tsworker_request *pending_next, **pending_link;
  void (*deliver)(tsjob *);
  const tsv *retained;
  size_t retained_count;
  void (*execute)(tsworker_request *);
};

static pthread_mutex_t worker_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t worker_ready = PTHREAD_COND_INITIALIZER;
static tsworker_request *worker_first, *worker_last;
static tsjobs worker_finished;
static tsworker_request *host_pending_workers;
static int worker_wake = -1;

static void *host_worker(void *unused __attribute__((unused))) {
  for (;;) {
    pthread_mutex_lock(&worker_lock);
    while (!worker_first)
      pthread_cond_wait(&worker_ready, &worker_lock);
    tsworker_request *request = worker_first;
    worker_first = request->waiting;
    if (!worker_first)
      worker_last = NULL;
    pthread_mutex_unlock(&worker_lock);

    request->execute(request);

    pthread_mutex_lock(&worker_lock);
    tsjob *completion = &request->completion;
    if (worker_finished.last)
      worker_finished.last->next = completion;
    else
      worker_finished.first = completion;
    worker_finished.last = completion;
    pthread_mutex_unlock(&worker_lock);

    uint64_t wake = 1;
    while (write(worker_wake, &wake, sizeof wake) < 0 && errno == EINTR) {
    }
  }
  return NULL;
}

static tsjob *host_worker_poll(int timeout) {
  struct pollfd fd = {.fd = worker_wake, .events = POLLIN};
  int status = poll(&fd, 1, timeout);
  if (status <= 0)
    return NULL;
  uint64_t wake;
  while (read(worker_wake, &wake, sizeof wake) < 0 && errno == EINTR) {
  }
  pthread_mutex_lock(&worker_lock);
  tsjob *batch = worker_finished.first;
  worker_finished = (tsjobs){0};
  pthread_mutex_unlock(&worker_lock);
  return batch;
}

static int host_start_workers(void) {
  if (worker_wake >= 0)
    return 0;
#ifdef __linux__
  worker_wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  if (worker_wake < 0)
    return errno;
  for (unsigned i = 0; i < 4; ++i) {
    pthread_t thread;
    int error = pthread_create(&thread, NULL, host_worker, NULL);
    if (error) {
      if (i)
        break;
      close(worker_wake);
      worker_wake = -1;
      return error;
    }
    pthread_detach(thread);
  }
  host_poll = host_worker_poll;
  return 0;
#else
  return ENOSYS;
#endif
}

static void deliver_worker(tsjob *completion) {
  tsworker_request *request = (tsworker_request *)completion;
  *request->pending_link = request->pending_next;
  if (request->pending_next)
    request->pending_next->pending_link = request->pending_link;

  // A delivery may submit the same request for another syscall or free it.
  // Root this value locally until delivery has finished.
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, request->retained, request->retained_count,
                            HEAP_ROOT_BOXED);
  completion->run = request->deliver;
  completion->run(completion);
  tsllvm_rt_heap_pop_roots(&roots);
}

static int host_submit(tsworker_request *request, const tsv *retained,
                       size_t retained_count) {
  int error = host_start_workers();
  if (error)
    return error;
  request->completion.realm = capture_realm();
  request->completion.next = NULL;
  request->waiting = NULL;
  request->retained = retained;
  request->retained_count = retained_count;
  request->deliver = request->completion.run;
  request->completion.run = deliver_worker;
  request->pending_next = host_pending_workers;
  request->pending_link = &host_pending_workers;
  if (host_pending_workers)
    host_pending_workers->pending_link = &request->pending_next;
  host_pending_workers = request;
  ++host_request_refs;
  pthread_mutex_lock(&worker_lock);
  if (worker_last)
    worker_last->waiting = request;
  else
    worker_first = request;
  worker_last = request;
  pthread_cond_signal(&worker_ready);
  pthread_mutex_unlock(&worker_lock);
  return 0;
}
