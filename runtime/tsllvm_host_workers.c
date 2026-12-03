// Bounded native workers for blocking operations. The worker owns only native
// request storage. The dispatcher alone interprets the completed JS payload.
#include <pthread.h>
#ifdef __linux__
#include <poll.h>
#include <sys/eventfd.h>
#elif defined(__APPLE__)
#include <fcntl.h>
#include <sys/event.h>
#endif

typedef struct tsworker_request tsworker_request;
struct tsworker_request {
  tsjob completion;
  tsworker_request *pending_next, **pending_link;
  void (*deliver)(tsjob *);
  const tsv *retained;
  size_t retained_count;
  void (*execute)(tsworker_request *);
};

#ifdef __clang__
typedef pthread_mutex_t tsworker_mutex __attribute__((capability("mutex")));

// Give Clang capability contracts for the existing pthread calls.
extern int pthread_mutex_lock(tsworker_mutex *mutex)
    __attribute__((acquire_capability(*mutex)));
extern int pthread_mutex_unlock(tsworker_mutex *mutex)
    __attribute__((release_capability(*mutex)));
#define WORKER_GUARDED_BY(lock) __attribute__((guarded_by(lock)))
#else
typedef pthread_mutex_t tsworker_mutex;
#define WORKER_GUARDED_BY(lock)
#endif

static tsworker_mutex worker_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t worker_ready = PTHREAD_COND_INITIALIZER;
static tsjobs worker_waiting WORKER_GUARDED_BY(worker_lock);
// The pending list and its GC traversal belong to the dispatcher thread.
static tsworker_request *host_pending_workers;

#if defined(__linux__) || defined(__APPLE__)
static tsjobs worker_finished WORKER_GUARDED_BY(worker_lock);
// The dispatcher sets the descriptor before pthread_create publishes it to the
// workers. It stays fixed once a worker has started.
static int worker_wake = -1;

#ifdef __linux__
static int worker_open_wake(void) {
  return eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
}

static void worker_notify(void) {
  uint64_t wake = 1;
  while (write(worker_wake, &wake, sizeof wake) < 0 && errno == EINTR) {
  }
}

static bool worker_wait(int timeout) {
  struct pollfd fd = {.fd = worker_wake, .events = POLLIN};
  if (poll(&fd, 1, timeout) <= 0)
    return false;
  uint64_t wake;
  while (read(worker_wake, &wake, sizeof wake) < 0 && errno == EINTR) {
  }
  return true;
}
#else
enum { WORKER_WAKE_EVENT = 1 };

static int worker_open_wake(void) {
  int fd = kqueue();
  if (fd < 0)
    return -1;
  struct kevent event;
  EV_SET(&event, WORKER_WAKE_EVENT, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, NULL);
  if (fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 ||
      kevent(fd, &event, 1, NULL, 0, NULL) < 0) {
    int error = errno;
    close(fd);
    errno = error;
    return -1;
  }
  return fd;
}

static void worker_notify(void) {
  struct kevent event;
  EV_SET(&event, WORKER_WAKE_EVENT, EVFILT_USER, 0, NOTE_TRIGGER, 0, NULL);
  while (kevent(worker_wake, &event, 1, NULL, 0, NULL) < 0 && errno == EINTR) {
  }
}

static bool worker_wait(int timeout) {
  struct kevent event;
  struct timespec delay = {.tv_sec = timeout / 1000,
                           .tv_nsec = (long)(timeout % 1000) * 1000000};
  return kevent(worker_wake, NULL, 0, &event, 1, timeout < 0 ? NULL : &delay) >
         0;
}
#endif

static void *host_worker(void *unused __attribute__((unused))) {
  for (;;) {
    pthread_mutex_lock(&worker_lock);
    while (!worker_waiting.first)
      pthread_cond_wait(&worker_ready, &worker_lock);
    tsworker_request *request = (tsworker_request *)take_job(&worker_waiting);
    pthread_mutex_unlock(&worker_lock);

    request->execute(request);

    pthread_mutex_lock(&worker_lock);
    append_job(&worker_finished, &request->completion);
    pthread_mutex_unlock(&worker_lock);

    worker_notify();
  }
  return NULL;
}

static tsjob *host_worker_poll(int timeout) {
  if (!worker_wait(timeout))
    return NULL;
  pthread_mutex_lock(&worker_lock);
  tsjob *batch = worker_finished.first;
  worker_finished = (tsjobs){0};
  pthread_mutex_unlock(&worker_lock);
  return batch;
}

static int host_start_workers(void) {
  if (worker_wake >= 0)
    return 0;
  worker_wake = worker_open_wake();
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
}
#else
static int host_start_workers(void) { return ENOSYS; }
#endif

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
  append_job(&worker_waiting, &request->completion);
  pthread_cond_signal(&worker_ready);
  pthread_mutex_unlock(&worker_lock);
  return 0;
}

#undef WORKER_GUARDED_BY
