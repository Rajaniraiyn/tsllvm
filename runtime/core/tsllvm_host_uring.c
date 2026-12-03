// Linux ring requests borrow the native path until the owner harvests the
// terminal CQE. The poller shares the worker eventfd and admission window.
#if defined(__linux__) && __has_include(<linux/io_uring.h>)
#include <fcntl.h>
#include <linux/io_uring.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#endif

// The extended-argument flag arrived in the same UAPI version as UNLINKAT.
#if defined(SYS_io_uring_setup) && defined(SYS_io_uring_register) &&           \
    defined(SYS_io_uring_enter) && defined(IORING_FEAT_EXT_ARG)
enum { HOST_RING_SIZE = 32 };

typedef struct {
  uint64_t token;
  tshost_request *request;
  int *error;
} tshost_ring_entry;

static struct {
  int fd;
  uint32_t *sq_head, *sq_tail, *sq_array, sq_mask;
  uint32_t *cq_head, *cq_tail, cq_mask;
  struct io_uring_sqe *sqes;
  struct io_uring_cqe *cqes;
  uint64_t generation;
  unsigned outstanding;
  tshost_ring_entry entries[HOST_RING_SIZE];
} host_ring = {.fd = -1};

static void host_ring_harvest(tsjobs *batch) {
  uint32_t head = __atomic_load_n(host_ring.cq_head, __ATOMIC_RELAXED);
  uint32_t tail = __atomic_load_n(host_ring.cq_tail, __ATOMIC_ACQUIRE);
  for (; head != tail; ++head) {
    const struct io_uring_cqe *cqe = &host_ring.cqes[head & host_ring.cq_mask];
    --host_ring.outstanding;
    if (!cqe->user_data)
      continue; // A cancel CQE never acknowledges the original request.
    tshost_ring_entry *entry =
        &host_ring.entries[cqe->user_data % HOST_RING_SIZE];
    if (entry->request && entry->token == cqe->user_data) {
      if (host_io_stats.enabled && cqe->res >= 0)
        ++host_io_stats.ring_successes;
      *entry->error = cqe->res < 0 ? -cqe->res : 0;
      append_job(batch, &entry->request->completion);
      entry->request = NULL;
    }
  }
  __atomic_store_n(host_ring.cq_head, head, __ATOMIC_RELEASE);
}

static bool host_ring_open(void) {
  const char *setting = getenv("TSLLVM_IO_URING");
  if (setting && strcmp(setting, "off") == 0)
    return false;

  struct io_uring_params params = {0};
  int fd = syscall(SYS_io_uring_setup, HOST_RING_SIZE, &params);
  if (fd < 0)
    return false;
  enum { PROBE_COUNT = IORING_OP_UNLINKAT + 1 };
  union {
    struct io_uring_probe probe;
    unsigned char bytes[sizeof(struct io_uring_probe) +
                        PROBE_COUNT * sizeof(struct io_uring_probe_op)];
  } supported = {0};
  if (!(params.features & IORING_FEAT_SINGLE_MMAP) ||
      syscall(SYS_io_uring_register, fd, IORING_REGISTER_PROBE, &supported,
              PROBE_COUNT) < 0 ||
      supported.probe.ops_len <= IORING_OP_UNLINKAT ||
      !(supported.probe.ops[IORING_OP_UNLINKAT].flags &
        IO_URING_OP_SUPPORTED)) {
    close(fd);
    return false;
  }

  size_t ring_size =
      params.cq_off.cqes + params.cq_entries * sizeof(struct io_uring_cqe);
  size_t sq_ring_size =
      params.sq_off.array + params.sq_entries * sizeof(uint32_t);
  if (sq_ring_size > ring_size)
    ring_size = sq_ring_size;
  size_t sqe_size = params.sq_entries * sizeof(struct io_uring_sqe);
  uint8_t *ring = mmap(NULL, ring_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
                       IORING_OFF_SQ_RING);
  struct io_uring_sqe *sqes = mmap(NULL, sqe_size, PROT_READ | PROT_WRITE,
                                   MAP_SHARED, fd, IORING_OFF_SQES);
  bool provider_open = worker_wake >= 0;
  if (ring == MAP_FAILED || sqes == MAP_FAILED || host_start_provider() ||
      syscall(SYS_io_uring_register, fd, IORING_REGISTER_EVENTFD, &worker_wake,
              1) < 0) {
    if (!provider_open && worker_wake >= 0)
      host_stop_provider();
    if (sqes != MAP_FAILED)
      munmap(sqes, sqe_size);
    if (ring != MAP_FAILED)
      munmap(ring, ring_size);
    close(fd);
    return false;
  }

  host_ring.fd = fd;
  host_ring.sq_head = (uint32_t *)(ring + params.sq_off.head);
  host_ring.sq_tail = (uint32_t *)(ring + params.sq_off.tail);
  host_ring.sq_array = (uint32_t *)(ring + params.sq_off.array);
  host_ring.sq_mask = *(uint32_t *)(ring + params.sq_off.ring_mask);
  host_ring.cq_head = (uint32_t *)(ring + params.cq_off.head);
  host_ring.cq_tail = (uint32_t *)(ring + params.cq_off.tail);
  host_ring.cq_mask = *(uint32_t *)(ring + params.cq_off.ring_mask);
  host_ring.sqes = sqes;
  host_ring.cqes = (struct io_uring_cqe *)(ring + params.cq_off.cqes);
  host_harvest_ring = host_ring_harvest;
  return true;
}

static bool host_ring_submit(struct io_uring_sqe submission) {
  if (host_ring.outstanding == HOST_RING_SIZE)
    return false;
  uint32_t tail = __atomic_load_n(host_ring.sq_tail, __ATOMIC_RELAXED);
  uint32_t sq_index = tail & host_ring.sq_mask;
  host_ring.sqes[sq_index] = submission;
  host_ring.sq_array[sq_index] = sq_index;
  __atomic_store_n(host_ring.sq_tail, tail + 1, __ATOMIC_RELEASE);
  long submitted =
      syscall(SYS_io_uring_enter, host_ring.fd, 1u, 0u, 0u, NULL, 0u);
  if (submitted != 1 &&
      __atomic_load_n(host_ring.sq_head, __ATOMIC_ACQUIRE) == tail) {
    // SQPOLL is disabled, so an unconsumed entry can be rolled back.
    __atomic_store_n(host_ring.sq_tail, tail, __ATOMIC_RELEASE);
    return false;
  }
  ++host_ring.outstanding;
  return true;
}

static void host_ring_cancel(tshost_request *request) {
  for (unsigned slot = 0; slot < HOST_RING_SIZE; ++slot) {
    const tshost_ring_entry *entry = &host_ring.entries[slot];
    if (entry->request == request) {
      host_ring_submit((struct io_uring_sqe){.opcode = IORING_OP_ASYNC_CANCEL,
                                             .addr = entry->token});
      return;
    }
  }
}

static bool host_ring_unlink(tshost_request *request, const char *path,
                             const tsv *retained, int *error) {
  static bool probed;
  if (!probed) {
    probed = true;
    host_ring_open();
  }
  if (host_ring.fd < 0 || host_ring.generation == UINT64_MAX / HOST_RING_SIZE)
    return false;

  // Limit in-flight requests to HOST_RING_SIZE. This also keeps the CQ from
  // overflowing if every outstanding operation finishes before the owner polls.
  unsigned slot = 0;
  while (slot < HOST_RING_SIZE && host_ring.entries[slot].request)
    ++slot;
  if (slot == HOST_RING_SIZE)
    return false;
  uint64_t token = ++host_ring.generation * HOST_RING_SIZE + slot;
  if (!host_ring_submit((struct io_uring_sqe){
          .opcode = IORING_OP_UNLINKAT,
          .fd = AT_FDCWD,
          .addr = (uintptr_t)path,
          .user_data = token,
      }))
    return false;
  host_ring.entries[slot] =
      (tshost_ring_entry){.token = token, .request = request, .error = error};
  host_track_request(request, retained, 1, host_ring_cancel);
  return true;
}
#else
static bool host_ring_unlink(tshost_request *request __attribute__((unused)),
                             const char *path __attribute__((unused)),
                             const tsv *retained __attribute__((unused)),
                             int *error __attribute__((unused))) {
  return false;
}
#endif
