// Test native terminal admission without a JS heap or generated executable.
#define _GNU_SOURCE
#define RT_LINKED(feature) 1
#define RT_HIDDEN
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef uint64_t tsv;
typedef struct tsrealm tsrealm;
typedef struct {
  int unused;
} tsheap_roots;
enum { HEAP_ROOT_BOXED };
static tsrealm *capture_realm(void) { return NULL; }
static tsrealm *enter_realm(tsrealm *realm) { return realm; }
static void leave_realm(tsrealm *realm) { (void)realm; }
static void tsllvm_rt_heap_push_roots(tsheap_roots *roots, const tsv *values,
                                      size_t count, int kind) {
  (void)roots;
  (void)values;
  (void)count;
  (void)kind;
}
static void tsllvm_rt_heap_pop_roots(tsheap_roots *roots) { (void)roots; }

// clang-format off
#include "../../runtime/core/tsllvm_dispatch.c"
static tsjob *(*host_poll)(int);
#include "../../runtime/core/tsllvm_host_workers.c"
#include "../../runtime/core/tsllvm_host_uring.c"
// clang-format on

static unsigned delivered, cancelled;
static int gate[2], started[2];

static void normal_delivery(tsjob *job) {
  (void)job;
  ++delivered;
}

static void cancel_delivery(tsjob *job) {
  (void)job;
  ++cancelled;
}

static void unexpected_work(tsworker_request *request) {
  (void)request;
  assert(false && "cancelled queued request reached a worker");
}

static void blocked_work(tsworker_request *request) {
  (void)request;
  assert(write(started[1], "x", 1) == 1);
  char token;
  assert(read(gate[0], &token, 1) == 1);
}

static void admit(tsjob *job) {
  while (job) {
    tsjob *next = job->next;
    host_deliver_request(job);
    job = next;
  }
}

static void test_workers(void) {
  assert(pipe(gate) == 0 && pipe(started) == 0);
  tsworker_request running[4];
  for (unsigned i = 0; i < 4; ++i) {
    running[i] = (tsworker_request){.host.completion.run = normal_delivery,
                                    .execute = blocked_work};
    assert(host_submit(&running[i], NULL, 0) == 0);
  }
  for (unsigned i = 0; i < 4; ++i) {
    char token;
    assert(read(started[0], &token, 1) == 1);
  }
  tsworker_request queued = {.host.completion.run = normal_delivery,
                             .execute = unexpected_work};
  assert(host_submit(&queued, NULL, 0) == 0);
  assert(tsllvm_host_cancel_request(queued.host.generation, cancel_delivery));
  assert(
      tsllvm_host_cancel_request(running[0].host.generation, cancel_delivery));
  assert(
      !tsllvm_host_cancel_request(running[0].host.generation, cancel_delivery));
  admit(host_poll(1000));
  assert(cancelled == 1 && !delivered && host_request_refs == 4);
  assert(!tsllvm_host_cancel_request(queued.host.generation, cancel_delivery));
  assert(write(gate[1], "xxxx", 4) == 4);
  for (unsigned i = 0; i < 4 && host_request_refs; ++i)
    admit(host_poll(1000));
  assert(cancelled == 2 && delivered == 3 && !host_request_refs);
  assert(close(gate[0]) == 0 && close(gate[1]) == 0);
  assert(close(started[0]) == 0 && close(started[1]) == 0);
}

static void test_readiness(void) {
  int fds[2];
  assert(pipe(fds) == 0);
  int fd = fds[0];
  tshost_request request = {.completion.run = normal_delivery};
  tshost_watch watch;
  assert(host_watch_fd(&watch, fd, false, &request, NULL, 0));
  assert(write(fds[1], "x", 1) == 1);
  assert(tsllvm_host_cancel_request(request.generation, cancel_delivery));
  uint64_t stale = request.generation;
  assert(close(fd) == 0 && close(fds[1]) == 0);
  assert(pipe(fds) == 0 && fds[0] == fd);
  admit(host_poll(1000));
  assert(cancelled == 3 && delivered == 3 && !host_request_refs);

  assert(host_watch_fd(&watch, fd, false, &request, NULL, 0));
  assert(!tsllvm_host_cancel_request(stale, cancel_delivery));
  admit(host_poll(0));
  assert(host_request_refs == 1 && delivered == 3);
  assert(write(fds[1], "x", 1) == 1);
  tsjob *harvested = host_poll(1000);
  assert(harvested == &request.completion);
  assert(tsllvm_host_cancel_request(request.generation, cancel_delivery));
  admit(harvested);
  admit(host_poll(0));
  assert(cancelled == 4 && delivered == 3 && !host_request_refs);
  assert(close(fd) == 0 && close(fds[1]) == 0);
}

static void test_writable(void) {
  int fds[2];
  assert(pipe(fds) == 0);
  assert(fcntl(fds[1], F_SETFL, O_NONBLOCK) == 0);
  char bytes[4096] = {0};
  size_t pending = 0;
  ssize_t count;
  while ((count = write(fds[1], bytes, sizeof bytes)) > 0)
    pending += (size_t)count;
  assert(pending && count == -1 && (errno == EAGAIN || errno == EWOULDBLOCK));

  unsigned before = delivered;
  tshost_request request = {.completion.run = normal_delivery};
  tshost_watch watch;
  assert(host_watch_fd(&watch, fds[1], true, &request, NULL, 0));
  assert(!host_poll(0) && host_request_refs == 1);
  while (pending) {
    count =
        read(fds[0], bytes, pending < sizeof bytes ? pending : sizeof bytes);
    assert(count > 0);
    pending -= (size_t)count;
  }
  admit(host_poll(1000));
  assert(delivered == before + 1 && !host_request_refs);
  assert(close(fds[0]) == 0 && close(fds[1]) == 0);
}

static void test_ring(void) {
  char path[] = "unlink.XXXXXX";
  int fd = mkstemp(path);
  assert(fd >= 0 && close(fd) == 0);
  tshost_request request = {.completion.run = normal_delivery};
  int error;
  if (host_ring_unlink(&request, path, NULL, &error)) {
    assert(tsllvm_host_cancel_request(request.generation, cancel_delivery));
    assert(host_request_refs == 1 && cancelled == 4);
    for (unsigned i = 0; i < 2 && host_request_refs; ++i)
      admit(host_poll(1000));
    assert(cancelled == 5 && delivered == 3 && !host_request_refs);
    assert(error == 0 || error == ECANCELED);
  }
  assert(unlink(path) == 0 || errno == ENOENT);
}

#if defined(SYS_io_uring_setup) && defined(SYS_io_uring_register) &&           \
    defined(SYS_io_uring_enter) && defined(IORING_FEAT_EXT_ARG)
static void test_ring_acknowledgement(void) {
  typeof(host_ring) saved = host_ring;
  unsigned before = cancelled;
  uint32_t head = 0, tail = 1;
  struct io_uring_cqe events[] = {
      {.user_data = 0},
      {.user_data = HOST_RING_SIZE, .res = -ECANCELED},
  };
  tshost_request request = {.completion.run = normal_delivery};
  int error = 0;
  host_ring.cq_head = &head;
  host_ring.cq_tail = &tail;
  host_ring.cq_mask = 1;
  host_ring.cqes = events;
  host_ring.outstanding = 2;
  host_ring.entries[0] = (tshost_ring_entry){HOST_RING_SIZE, &request, &error};
  host_track_request(&request, NULL, 0, NULL);
  assert(tsllvm_host_cancel_request(request.generation, cancel_delivery));
  tsjobs ready = {0};
  host_ring_harvest(&ready);
  assert(head == 1 && !ready.first && host_request_refs == 1);
  assert(!error && cancelled == before);
  tail = 2;
  host_ring_harvest(&ready);
  assert(head == 2 && !host_ring.outstanding && error == ECANCELED);
  admit(ready.first);
  assert(cancelled == before + 1 && !host_request_refs);
  host_ring = saved;
}
#endif

int main(void) {
  test_workers();
  test_readiness();
  test_ring();
#if defined(SYS_io_uring_setup) && defined(SYS_io_uring_register) &&           \
    defined(SYS_io_uring_enter) && defined(IORING_FEAT_EXT_ARG)
  test_ring_acknowledgement();
#endif
  test_writable();
  assert(!host_pending_requests && !host_watches);
}
