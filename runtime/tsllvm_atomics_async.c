// The owner thread both registers and removes waiters. A location consists
// of the shared backing store's identity and a byte offset, even across grow.
typedef struct tsatomic_waiter {
  struct tsatomic_waiter *next;
  struct tsatomic_waiter **previous;
  tsatomic_wait_location location;
  tstimer *deadline;
  tspromise *promise;
  tsrealm *realm;
} tsatomic_waiter;

static tsatomic_waiter *atomics_waiters, *atomics_notified;
static tsatomic_waiter **atomics_waiter_tail = &atomics_waiters;
static tsatomic_waiter **atomics_notified_tail = &atomics_notified;

static void remove_atomic_waiter(tsatomic_waiter *waiter) {
  *waiter->previous = waiter->next;
  if (waiter->next)
    waiter->next->previous = waiter->previous;
  else
    atomics_waiter_tail = waiter->previous;
}

static void settle_atomic_waiter(tsatomic_waiter *waiter, const char *reason) {
  tsrealm *saved = enter_realm(waiter->realm);
  settle(waiter->promise, false, from_str(ascii(reason)));
  leave_realm(saved);
}

static void atomic_wait_deadline(void *payload) {
  tsatomic_waiter *waiter = payload;
  settle_atomic_waiter(waiter, "timed-out");
  remove_atomic_waiter(waiter);
  free(waiter);
}

static void run_atomic_notifications(tsjob *job) {
  (void)job;
  while (atomics_notified) {
    tsatomic_waiter *waiter = atomics_notified;
    settle_atomic_waiter(waiter, "ok");
    atomics_notified = waiter->next;
    free(waiter);
  }
  atomics_notified_tail = &atomics_notified;
}

static tsjob atomic_notification_job = {.run = run_atomic_notifications,
                                        .kind = JOB_ATOMICS_NOTIFY};

PROMISE_NATIVE(atomics_wait_async) {
  tsatomic_wait_location location;
  tsatomic_wait_result result;
  if (!atomic_prepare_wait(args, count, &location, &result))
    return TSV_EXCEPTION;
  bool pending = result == ATOMIC_WAITING;
  tsv value;
  if (pending) {
    activate_dynamic_dispatcher();
    init_promise();
    tspromise *promise = new_promise(promise_prototype);
    tsatomic_waiter *waiter = heap_alloc_external(sizeof *waiter);
    *waiter = (tsatomic_waiter){.previous = atomics_waiter_tail,
                                .location = location,
                                .promise = promise,
                                .realm = capture_realm()};
    *atomics_waiter_tail = waiter;
    atomics_waiter_tail = &waiter->next;
    if (location.nanoseconds > 0) {
      // The Node foreground adapter rounds the requested delay to ms.
      uint64_t delay = ((uint64_t)location.nanoseconds + 500000) / 1000000;
      waiter->deadline =
          stage_native_timer(delay, atomic_wait_deadline, waiter);
    }
    value = boxed_object(promise);
  } else {
    value =
        from_str(ascii(result == ATOMIC_NOT_EQUAL ? "not-equal" : "timed-out"));
  }
  tsv record = tsllvm_rt_object_new();
  define(as_object(record), ascii("async"), from_bool(pending), DATA_PROPERTY);
  define(as_object(record), ascii("value"), value, DATA_PROPERTY);
  return record;
}

PROMISE_NATIVE(atomics_notify) {
  uint64_t length, index;
  tsview *view = atomic_validate_view(tsllvm_rt_arg(args, count, 0),
                                      "Atomics.notify", true, &length);
  if (!view ||
      !atomic_index(tsllvm_rt_arg(args, count, 1), view, 0, true, &index))
    return TSV_EXCEPTION;
  tsv input = tsllvm_rt_arg(args, count, 2);
  double limit = UINT32_MAX;
  if (input != TSV_UNDEFINED && !numeric_value(input, &limit))
    return TSV_EXCEPTION;
  uint32_t count_to_wake = (uint32_t)fmin(fmax(limit, 0), UINT32_MAX);
  tsbuffer *buffer = view_buffer(view);
  if (!buffer->shared || !count_to_wake)
    return from_d(0);

  uint64_t offset = view->offset + index * binary_element_size(view->type);
  uint32_t woken = 0;
  for (tsatomic_waiter *waiter = atomics_waiters, *next;
       waiter && woken < count_to_wake; waiter = next) {
    next = waiter->next;
    if (waiter->location.buffer != buffer || waiter->location.offset != offset)
      continue;
    remove_atomic_waiter(waiter);
    cancel_timer(waiter->deadline);
    waiter->next = NULL;
    if (!atomics_notified)
      append_job(&foreground_jobs, &atomic_notification_job);
    *atomics_notified_tail = waiter;
    atomics_notified_tail = &waiter->next;
    ++woken;
  }
  return from_d(woken);
}
