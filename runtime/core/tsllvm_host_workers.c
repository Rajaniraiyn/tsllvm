// Bounded native workers for blocking operations. The worker owns only native
// request storage. The dispatcher alone interprets the completed JS payload.
#include <pthread.h>
#ifdef __linux__
#include <sys/epoll.h>
#include <sys/eventfd.h>
#elif defined(__APPLE__)
#include <fcntl.h>
#include <sys/event.h>
#endif

typedef struct tsworker_request tsworker_request;
typedef struct tsworker_lane tsworker_lane;
struct tsworker_request {
  tshost_request host;
  void (*execute)(tsworker_request *);
  tsworker_lane *lane;
};

typedef struct tshost_watch {
  struct tshost_watch *next;
  uintptr_t generation;
  tshost_request *request;
  int fd;
  bool writable;
} tshost_watch;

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
struct tsworker_lane {
  pthread_cond_t ready;
  tsjobs waiting WORKER_GUARDED_BY(worker_lock);
  unsigned limit;
  bool started;
};

static tsworker_lane worker_files = {.ready = PTHREAD_COND_INITIALIZER,
                                     .limit = 4};
static tsworker_lane worker_dns = {.ready = PTHREAD_COND_INITIALIZER,
                                   .limit = 2};

#if defined(__linux__) || defined(__APPLE__)
static tsjobs worker_finished WORKER_GUARDED_BY(worker_lock);
// The dispatcher sets the descriptor before pthread_create publishes it to the
// workers. It stays fixed once a worker has started.
static int worker_wake = -1;
static tshost_watch *host_watches;
static uintptr_t host_watch_generation;
static void (*host_harvest_ring)(tsjobs *);
enum { HOST_POLL_BATCH = 16 };

static struct {
  bool enabled;
  uint64_t wakeups, batches, completions, ring_successes;
} host_io_stats;

static void host_report_io(void) {
  fprintf(stderr,
          "tsllvm-io wakeups=%" PRIu64 " batches=%" PRIu64
          " completions=%" PRIu64 " ring=%" PRIu64 "\n",
          host_io_stats.wakeups, host_io_stats.batches,
          host_io_stats.completions, host_io_stats.ring_successes);
}

#ifdef __linux__
static int worker_epoll = -1;

static int worker_open_wake(void) {
  int epoll = epoll_create1(EPOLL_CLOEXEC);
  if (epoll < 0)
    return -1;
  int fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  struct epoll_event event = {.events = EPOLLIN};
  if (fd < 0 || epoll_ctl(epoll, EPOLL_CTL_ADD, fd, &event) < 0) {
    int error = errno;
    if (fd >= 0)
      close(fd);
    close(epoll);
    errno = error;
    return -1;
  }
  worker_epoll = epoll;
  return fd;
}

static void worker_close_wake(void) {
  close(worker_epoll);
  close(worker_wake);
}

static void worker_notify(void) {
  uint64_t wake = 1;
  while (write(worker_wake, &wake, sizeof wake) < 0 && errno == EINTR) {
  }
}

static void worker_consume_wake(void) {
  uint64_t wake;
  while (read(worker_wake, &wake, sizeof wake) < 0 && errno == EINTR) {
  }
}

static int host_poll_events(int timeout, uintptr_t *events) {
  struct epoll_event native[HOST_POLL_BATCH];
  int count = epoll_wait(worker_epoll, native, HOST_POLL_BATCH, timeout);
  for (int i = 0; i < count; ++i)
    events[i] = native[i].data.u64;
  return count;
}

static int host_register_watch(int fd, uintptr_t generation, bool writable) {
  struct epoll_event event = {.events = (writable ? EPOLLOUT : EPOLLIN) |
                                        EPOLLONESHOT,
                              .data.u64 = generation};
  return epoll_ctl(worker_epoll, EPOLL_CTL_ADD, fd, &event);
}

static void host_unregister_watch(tshost_watch *watch,
                                  bool cancel __attribute__((unused))) {
  epoll_ctl(worker_epoll, EPOLL_CTL_DEL, watch->fd, NULL);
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

static void worker_close_wake(void) { close(worker_wake); }

static void worker_notify(void) {
  struct kevent event;
  EV_SET(&event, WORKER_WAKE_EVENT, EVFILT_USER, 0, NOTE_TRIGGER, 0, NULL);
  while (kevent(worker_wake, &event, 1, NULL, 0, NULL) < 0 && errno == EINTR) {
  }
}

static void worker_consume_wake(void) {}

static int host_poll_events(int timeout, uintptr_t *events) {
  struct kevent native[HOST_POLL_BATCH];
  struct timespec delay = {.tv_sec = timeout / 1000,
                           .tv_nsec = (long)(timeout % 1000) * 1000000};
  int count = kevent(worker_wake, NULL, 0, native, HOST_POLL_BATCH,
                     timeout < 0 ? NULL : &delay);
  for (int i = 0; i < count; ++i)
    events[i] = (uintptr_t)native[i].udata;
  return count;
}

static int host_register_watch(int fd, uintptr_t generation, bool writable) {
  struct kevent event;
  EV_SET(&event, fd, writable ? EVFILT_WRITE : EVFILT_READ, EV_ADD | EV_ONESHOT,
         0, 0, (void *)generation);
  return kevent(worker_wake, &event, 1, NULL, 0, NULL);
}

static void host_unregister_watch(tshost_watch *watch, bool cancel) {
  // EV_ONESHOT removes the filter during a normal harvest.
  if (cancel) {
    struct kevent event;
    EV_SET(&event, watch->fd, watch->writable ? EVFILT_WRITE : EVFILT_READ,
           EV_DELETE, 0, 0, NULL);
    while (kevent(worker_wake, &event, 1, NULL, 0, NULL) < 0 &&
           errno == EINTR) {
    }
  }
}
#endif

static void host_publish_finished(tshost_request *request) {
  pthread_mutex_lock(&worker_lock);
  append_job(&worker_finished, &request->completion);
  pthread_mutex_unlock(&worker_lock);
  worker_notify();
}

static void *host_worker(void *context) {
  tsworker_lane *lane = context;
  for (;;) {
    pthread_mutex_lock(&worker_lock);
    while (!lane->waiting.first)
      pthread_cond_wait(&lane->ready, &worker_lock);
    tsworker_request *request = (tsworker_request *)take_job(&lane->waiting);
    pthread_mutex_unlock(&worker_lock);

    request->execute(request);

    host_publish_finished(&request->host);
  }
  return NULL;
}

static tsjob *host_provider_poll(int timeout) {
  uintptr_t events[HOST_POLL_BATCH];
  int count = host_poll_events(timeout, events);
  tsjobs batch = {0};
  for (int i = 0; i < count; ++i) {
    if (!events[i]) {
      if (host_io_stats.enabled)
        ++host_io_stats.wakeups;
      worker_consume_wake();
      pthread_mutex_lock(&worker_lock);
      batch = worker_finished;
      worker_finished = (tsjobs){0};
      pthread_mutex_unlock(&worker_lock);
      if (host_harvest_ring)
        host_harvest_ring(&batch);
      break;
    }
  }
  for (int i = 0; i < count; ++i) {
    if (!events[i])
      continue;
    // A kernel event carries a generation, never a reusable fd or pointer.
    tshost_watch **link = &host_watches;
    while (*link && (*link)->generation != events[i])
      link = &(*link)->next;
    tshost_watch *watch = *link;
    if (watch) {
      *link = watch->next;
      host_unregister_watch(watch, false);
      append_job(&batch, &watch->request->completion);
    }
  }
  if (host_io_stats.enabled && batch.first) {
    ++host_io_stats.batches;
    for (tsjob *job = batch.first; job; job = job->next)
      ++host_io_stats.completions;
  }
  return batch.first;
}

static void host_cancel_watch(tshost_request *request) {
  tshost_watch **link = &host_watches;
  while (*link && (*link)->request != request)
    link = &(*link)->next;
  if (*link) {
    tshost_watch *watch = *link;
    *link = watch->next;
    host_unregister_watch(watch, true);
    host_publish_finished(request);
  }
}

static bool host_watch_fd(tshost_watch *watch, int fd, bool writable,
                          tshost_request *request, const tsv *retained,
                          size_t retained_count) {
  if (host_watch_generation == UINTPTR_MAX) {
    errno = EOVERFLOW;
    return false;
  }
  uintptr_t generation = ++host_watch_generation;
  if (host_register_watch(fd, generation, writable) < 0)
    return false;
  *watch = (tshost_watch){.next = host_watches,
                          .generation = generation,
                          .request = request,
                          .fd = fd,
                          .writable = writable};
  host_watches = watch;
  host_track_request(request, retained, retained_count, host_cancel_watch);
  return true;
}

static int host_start_provider(void) {
  if (worker_wake >= 0)
    return 0;
  worker_wake = worker_open_wake();
  if (worker_wake < 0)
    return errno;
  if (!host_io_stats.enabled && getenv("TSLLVM_IO_STATS"))
    host_io_stats.enabled = atexit(host_report_io) == 0;
  host_poll = host_provider_poll;
  return 0;
}

static void host_stop_provider(void) {
  worker_close_wake();
  worker_wake = -1;
  host_poll = NULL;
}

static int host_start_workers(tsworker_lane *lane) {
  if (lane->started)
    return 0;
  bool provider_open = worker_wake >= 0;
  int error = host_start_provider();
  if (error)
    return error;
  for (unsigned i = 0; i < lane->limit; ++i) {
    pthread_t thread;
    error = pthread_create(&thread, NULL, host_worker, lane);
    if (error) {
      if (i)
        break;
      if (!provider_open)
        host_stop_provider();
      return error;
    }
    pthread_detach(thread);
  }
  lane->started = true;
  return 0;
}

static void host_cancel_worker(tshost_request *host) {
  tsworker_request *request = (tsworker_request *)host;
  pthread_mutex_lock(&worker_lock);
  tsjobs *queue = &request->lane->waiting;
  tsjob *previous = NULL;
  tsjob *job = queue->first;
  while (job && job != &host->completion) {
    previous = job;
    job = job->next;
  }
  if (job) {
    if (previous)
      previous->next = job->next;
    else
      queue->first = job->next;
    if (queue->last == job)
      queue->last = previous;
    append_job(&worker_finished, job);
  }
  pthread_mutex_unlock(&worker_lock);
  if (job)
    worker_notify();
}
#else
static int host_start_provider(void) { return ENOSYS; }
static void host_cancel_worker(tshost_request *request
                               __attribute__((unused))) {}
static int host_start_workers(tsworker_lane *lane __attribute__((unused))) {
  return ENOSYS;
}
static bool host_watch_fd(tshost_watch *watch __attribute__((unused)),
                          int fd __attribute__((unused)),
                          bool writable __attribute__((unused)),
                          tshost_request *request __attribute__((unused)),
                          const tsv *retained __attribute__((unused)),
                          size_t count __attribute__((unused))) {
  return false;
}
#endif

static int host_submit_in_lane(tsworker_lane *lane, tsworker_request *request,
                               const tsv *retained, size_t retained_count) {
  int error = host_start_workers(lane);
  if (error)
    return error;
  request->lane = lane;
  host_track_request(&request->host, retained, retained_count,
                     host_cancel_worker);
  pthread_mutex_lock(&worker_lock);
  append_job(&lane->waiting, &request->host.completion);
  pthread_cond_signal(&lane->ready);
  pthread_mutex_unlock(&worker_lock);
  return 0;
}

static int host_submit(tsworker_request *request, const tsv *retained,
                       size_t retained_count) {
  return host_submit_in_lane(&worker_files, request, retained, retained_count);
}

#undef WORKER_GUARDED_BY
