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
  void (*execute)(tsworker_request *);
};

static pthread_mutex_t worker_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t worker_ready = PTHREAD_COND_INITIALIZER;
static tsworker_request *worker_first, *worker_last;
static tsjobs worker_finished;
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

static int host_submit(tsworker_request *request) {
  int error = host_start_workers();
  if (error)
    return error;
  request->completion.realm = active_realm;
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
