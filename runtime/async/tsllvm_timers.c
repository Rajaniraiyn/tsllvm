// Timer eligibility is grouped by delay. Each sweep uses one clock sample;
// callback checkpoints may cancel another timer in that same sweep.
typedef struct tstimer tstimer;
typedef struct tstimer_group tstimer_group;
struct tstimer {
  tsobject object;
  tstimer *next, *previous;
  tstimer_group *group;
  union {
    tsv callback;
    void (*native_entry)(void *);
  };
  union {
    uint64_t id;
    void *payload;
  };
  uint64_t count, start, delay;
  bool active, referenced, immediate, repeat, cancelled, numeric_id;
  bool native_timer;
  tsv args[];
};

struct tstimer_group {
  tstimer_group *next;
  tstimer *head, *tail;
  uint64_t expiry, priority;
  size_t heap_index;
  uint64_t delay;
};

static tsv timeout_prototype, immediate_prototype;
static tstimer *immediate_head, *immediate_tail;
static tstimer *pending_native_timers;
static tstimer **pending_native_tail = &pending_native_timers;
static tsordered_table known_timer_ids = {.order.previous =
                                              &known_timer_ids.order};
static tstimer_group *timer_groups, *running_group;
static tstimer_group **deadline_heap;
static size_t deadline_count, deadline_capacity;
static uint64_t timer_refs, timer_priority, next_timer_id = 1;

static uint64_t monotonic_ms(void) {
  struct timespec stamp;
  if (clock_gettime(CLOCK_MONOTONIC, &stamp))
    fatal("cannot read the monotonic timer clock");
  return (uint64_t)stamp.tv_sec * 1000 + (uint64_t)stamp.tv_nsec / 1000000;
}

static tstimer *as_timer(tsv value) {
  return is_plain_object(value) &&
                 as_object(value)->header.kind == TSV_HEAP_TIMER
             ? (tstimer *)as_object(value)
             : NULL;
}

static void update_timer_active(tstimer *timer, bool active) {
  if (timer->active == active)
    return;
  if (timer->referenced)
    timer_refs = active ? timer_refs + 1 : timer_refs - 1;
  timer->active = active;
}

static void update_timer_ref(tstimer *timer, bool referenced) {
  if (timer->referenced == referenced)
    return;
  if (timer->active)
    timer_refs = referenced ? timer_refs + 1 : timer_refs - 1;
  timer->referenced = referenced;
}

static bool earlier(const tstimer_group *left, const tstimer_group *right) {
  return left->expiry < right->expiry ||
         (left->expiry == right->expiry && left->priority < right->priority);
}

static void set_deadline(size_t index, tstimer_group *group) {
  deadline_heap[index] = group;
  group->heap_index = index;
}

static void move_deadline(size_t index, tstimer_group *group) {
  while (index) {
    size_t parent = (index - 1) / 2;
    if (!earlier(group, deadline_heap[parent]))
      break;
    set_deadline(index, deadline_heap[parent]);
    index = parent;
  }
  while (index < deadline_count / 2) {
    size_t child = index * 2 + 1;
    if (child + 1 < deadline_count &&
        earlier(deadline_heap[child + 1], deadline_heap[child]))
      ++child;
    if (!earlier(deadline_heap[child], group))
      break;
    set_deadline(index, deadline_heap[child]);
    index = child;
  }
  set_deadline(index, group);
}

static void add_deadline(tstimer_group *group) {
  if (deadline_count == deadline_capacity) {
    deadline_capacity = deadline_capacity ? deadline_capacity * 2 : 8;
    deadline_heap =
        xrealloc(deadline_heap, deadline_capacity * sizeof *deadline_heap);
  }
  size_t index = deadline_count++;
  move_deadline(index, group);
}

static void remove_group(tstimer_group *group) {
  tstimer_group **link = &timer_groups;
  while (*link != group)
    link = &(*link)->next;
  *link = group->next;
  size_t last = --deadline_count;
  if (group->heap_index != last)
    move_deadline(group->heap_index, deadline_heap[last]);
  free(group);
}

static void unlink_timer(tstimer *timer) {
  tstimer_group *group = timer->group;
  if (!group)
    return;
  if (timer->previous)
    timer->previous->next = timer->next;
  else
    group->head = timer->next;
  if (timer->next)
    timer->next->previous = timer->previous;
  else
    group->tail = timer->previous;
  timer->previous = timer->next = NULL;
  timer->group = NULL;
  if (!group->head && group != running_group)
    remove_group(group);
}

static void insert_timer(tstimer *timer, uint64_t stamp) {
  unlink_timer(timer);
  tstimer_group *group = timer_groups;
  while (group && group->delay != timer->delay)
    group = group->next;
  if (!group) {
    group = xrealloc(NULL, sizeof *group);
    *group = (tstimer_group){.next = timer_groups,
                             .delay = timer->delay,
                             .expiry = stamp + timer->delay,
                             .priority = ++timer_priority};
    timer_groups = group;
    add_deadline(group);
  }
  timer->start = stamp;
  timer->group = group;
  timer->previous = group->tail;
  if (group->tail)
    group->tail->next = timer;
  else
    group->head = timer;
  group->tail = timer;
  update_timer_active(timer, true);
}

static void forget_timer(tstimer *timer) {
  if (!timer->numeric_id)
    return;
  collection_delete(&known_timer_ids, from_d((double)timer->id));
  timer->numeric_id = false;
}

static void cancel_timer(tstimer *timer) {
  if (!timer)
    return;
  timer->cancelled = true;
  unlink_timer(timer);
  update_timer_active(timer, false);
  forget_timer(timer);
  if (timer->immediate)
    timer->referenced = false;
}

// Node installs delayed foreground tasks when it next services its platform
// queue. Native timers then share the deadline heap without adding a ref.
static tstimer *stage_native_timer(uint64_t delay, void (*entry)(void *),
                                   void *payload) {
  tstimer *timer = heap_alloc_layout(sizeof *timer, HEAP_TIMER);
  *timer = (tstimer){.native_entry = entry,
                     .payload = payload,
                     .delay = delay,
                     .native_timer = true};
  *pending_native_tail = timer;
  pending_native_tail = &timer->next;
  return timer;
}

static void install_native_timers(void) {
  if (!pending_native_timers)
    return;
  uint64_t now = monotonic_ms();
  while (pending_native_timers) {
    tstimer *timer = pending_native_timers;
    pending_native_timers = timer->next;
    timer->next = NULL;
    if (!timer->cancelled)
      insert_timer(timer, now);
  }
  pending_native_tail = &pending_native_timers;
}

static tstimer *timer_from_id(tsv id) {
  if (!is_num(id) && !is_str(id))
    return NULL;
  double wanted = to_number(id);
  if (is_str(id) &&
      (!isfinite(wanted) || !str_eq(as_str(id), num_to_str(wanted))))
    return NULL;
  const tscollection_entry *entry =
      collection_find(&known_timer_ids, from_d(wanted));
  return entry ? as_timer(entry->value) : NULL;
}

PROMISE_NATIVE(clear_timeout) {
  tsv value = tsllvm_rt_arg(args, count, 0);
  tstimer *timer = as_timer(value);
  if (!timer)
    timer = timer_from_id(value);
  if (timer && !timer->immediate)
    cancel_timer(timer);
  return TSV_UNDEFINED;
}

PROMISE_NATIVE(clear_immediate) {
  tstimer *timer = as_timer(tsllvm_rt_arg(args, count, 0));
  if (timer && timer->immediate)
    cancel_timer(timer);
  return TSV_UNDEFINED;
}

PROMISE_NATIVE(timer_ref) {
  tstimer *timer = as_timer(receiver);
  if (timer && !(timer->immediate && !timer->active))
    update_timer_ref(timer, true);
  return receiver;
}

PROMISE_NATIVE(timer_unref) {
  tstimer *timer = as_timer(receiver);
  if (timer)
    update_timer_ref(timer, false);
  return receiver;
}

PROMISE_NATIVE(timer_has_ref) {
  tstimer *timer = as_timer(receiver);
  return from_bool(timer && timer->referenced);
}

PROMISE_NATIVE(timer_refresh) {
  tstimer *timer = as_timer(receiver);
  if (timer && !timer->immediate && !timer->cancelled)
    insert_timer(timer, monotonic_ms());
  return receiver;
}

PROMISE_NATIVE(timer_close) {
  tstimer *timer = as_timer(receiver);
  if (timer && !timer->immediate)
    cancel_timer(timer);
  return receiver;
}

PROMISE_NATIVE(timer_dispose) {
  cancel_timer(as_timer(receiver));
  return TSV_UNDEFINED;
}

PROMISE_NATIVE(timer_primitive) {
  tstimer *timer = as_timer(receiver);
  if (!timer || timer->immediate)
    return TSV_UNDEFINED;
  tsv id = from_d((double)timer->id);
  if (!timer->numeric_id) {
    collection_put(&known_timer_ids, id, receiver);
    timer->numeric_id = true;
  }
  return id;
}

static void timeout_warning(double delay, const char *name,
                            const char *message) {
  tsstr *text = str_concat(num_to_str(delay), ascii(" "));
  text = str_concat(text, ascii(message));
  text = str_concat(text, ascii("\nTimeout duration was set to 1."));
  enqueue_warning(name, text);
}

static tsv register_timer(const tsv *args, uint64_t count, bool immediate,
                          bool repeat) {
  tsv callback = tsllvm_rt_arg(args, count, 0);
  if (!is_function(callback))
    return invalid_callback(callback, "callback");
  uint32_t delay = 0;
  if (!immediate) {
    tsv input = tsllvm_rt_arg(args, count, 1);
    if (input != TSV_UNDEFINED) {
      tsv number = tsllvm_rt_binary_mul(input, from_d(1));
      if (number == TSV_EXCEPTION)
        return number;
      double duration = to_d(number);
      static bool warned_negative, warned_nan;
      if (duration > 2147483647)
        timeout_warning(duration, "TimeoutOverflowWarning",
                        "does not fit into a 32-bit signed integer.");
      else if (duration < 0 && !warned_negative) {
        warned_negative = true;
        timeout_warning(duration, "TimeoutNegativeWarning",
                        "is a negative number.");
      } else if (isnan(duration) && !warned_nan) {
        warned_nan = true;
        timeout_warning(duration, "TimeoutNaNWarning", "is not a number.");
      }
      if (duration >= 1 && duration <= 2147483647)
        delay = (uint32_t)duration;
    }
    if (!delay)
      delay = 1;
  }
  unsigned skip = immediate ? 1 : 2;
  uint64_t arguments = count > skip ? count - skip : 0;
  if (arguments > (SIZE_MAX - sizeof(tstimer)) / sizeof(tsv))
    fatal("too many timer arguments");
  tstimer *timer =
      heap_alloc_layout(sizeof *timer + arguments * sizeof(tsv), HEAP_TIMER);
  *timer = (tstimer){
      .object = {.header = {0, 0, TSV_HEAP_TIMER},
                 .properties = {.prototype = immediate ? immediate_prototype
                                                       : timeout_prototype}},
      .callback = callback,
      .count = arguments,
      .id = ++next_timer_id,
      .delay = delay,
      .referenced = true,
      .immediate = immediate,
      .repeat = repeat};
  if (arguments)
    memcpy(timer->args, args + skip, arguments * sizeof(tsv));
  if (immediate) {
    if (immediate_tail)
      immediate_tail->next = timer;
    else
      immediate_head = timer;
    immediate_tail = timer;
    update_timer_active(timer, true);
  } else {
    insert_timer(timer, monotonic_ms());
  }
  return boxed_object(timer);
}

PROMISE_NATIVE(set_timeout) {
  return register_timer(args, count, false, false);
}
PROMISE_NATIVE(set_interval) {
  return register_timer(args, count, false, true);
}
PROMISE_NATIVE(set_immediate) {
  return register_timer(args, count, true, false);
}

static tsv run_timer_callback(tstimer *timer, bool immediate) {
  tsstack_frame scope;
  if (RT_LINKED(TSLLVM_LINK_STACKS)) {
    const void *site = immediate ? (const void *)&node_process_immediate
                                 : (const void *)&node_list_timeout;
    tsllvm_rt_stack_enter(&scope, site, timer->callback);
  }
  tsv result =
      call_js(timer->callback, boxed_object(timer), timer->args, timer->count);
  if (RT_LINKED(TSLLVM_LINK_STACKS))
    tsllvm_rt_stack_leave(&scope);
  return result;
}

static void run_immediates(void) {
  tstimer *batch = immediate_head;
  if (!batch)
    return;
  immediate_head = immediate_tail = NULL;
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, &batch, 1, HEAP_ROOT_RAW);
  while (batch) {
    tstimer *timer = batch;
    batch = timer->next;
    timer->next = NULL;
    if (timer->cancelled)
      continue;
    update_timer_active(timer, false);
    timer->referenced = false;
    tsv result = run_timer_callback(timer, true);
    if (result == TSV_EXCEPTION)
      host_uncaught(UNCAUGHT_CALLBACK);
    checkpoint(batch != NULL);
  }
  tsllvm_rt_heap_pop_roots(&roots);
}

static tstimer_group *earliest_group(void) {
  return deadline_count ? deadline_heap[0] : NULL;
}

static void run_timers(uint64_t now) {
  bool ran = false;
  for (;;) {
    tstimer_group *group = earliest_group();
    if (!group || group->expiry > now)
      break;
    running_group = group;
    while (group->head) {
      tstimer *timer = group->head;
      uint64_t due = timer->start + timer->delay;
      if (due > now) {
        group->expiry = due;
        group->priority = ++timer_priority;
        move_deadline(group->heap_index, group);
        break;
      }
      if (ran) {
        // A resumed await can collect after a microtask cancels this timer.
        tsheap_roots roots;
        tsllvm_rt_heap_push_roots(&roots, &timer, 1, HEAP_ROOT_RAW);
        checkpoint(true);
        tsllvm_rt_heap_pop_roots(&roots);
      }
      if (timer->group != group)
        continue;
      unlink_timer(timer);
      uint64_t start = timer->repeat ? monotonic_ms() : 0;
      tsv result = TSV_UNDEFINED;
      if (timer->native_timer)
        timer->native_entry(timer->payload);
      else
        result = run_timer_callback(timer, false);
      if (timer->repeat && !timer->cancelled)
        insert_timer(timer, start);
      if (!timer->group) {
        update_timer_active(timer, false);
        forget_timer(timer);
      }
      if (result == TSV_EXCEPTION)
        host_uncaught(UNCAUGHT_CALLBACK);
      ran = true;
    }
    running_group = NULL;
    if (!group->head)
      remove_group(group);
  }
  if (ran)
    checkpoint(false);
}

static bool has_foreground_work(void) {
  return pending_native_timers || foreground_jobs.first;
}

static void run_foreground_turn(void) {
  install_native_timers();
  tsjob *job = take_job(&foreground_jobs);
  if (job) {
    run_job(job);
    checkpoint(false);
  }
}

static void run_referenced_work(void) {
  run_timers(monotonic_ms());
  while (timer_refs || host_request_refs) {
    if (finalization_jobs.first) {
      finalization_turn();
    } else if (host_request_refs) {
      tstimer_group *group = earliest_group();
      int timeout = 0;
      if (!immediate_head && !has_foreground_work()) {
        uint64_t now = monotonic_ms();
        uint64_t delay = group && group->expiry > now ? group->expiry - now : 0;
        timeout = group ? delay > INT32_MAX ? INT32_MAX : (int)delay : -1;
      }
      run_host_completions(timeout);
    } else if (!immediate_head && !has_foreground_work()) {
      tstimer_group *group = earliest_group();
      uint64_t now = monotonic_ms();
      if (group && group->expiry > now) {
        uint64_t delay = group->expiry - now;
        struct timespec wait = {(time_t)(delay / 1000),
                                (long)(delay % 1000) * 1000000};
        while (nanosleep(&wait, &wait) && errno == EINTR) {
        }
      }
    }
    run_foreground_turn();
    run_immediates();
    run_timers(monotonic_ms());
    heap_collect_at_host_boundary();
  }
}

static void timer_loop(void) {
  do {
    heap_collect_at_host_boundary();
    if (timer_refs || host_request_refs)
      run_referenced_work();
    // Foreground tasks are unref'd. The host drains them after returning
    // from its event loop and reenters the loop if they create ref'd work.
    while (has_foreground_work())
      run_foreground_turn();
    while (finalization_jobs.first)
      finalization_turn();
  } while (timer_refs || host_request_refs || has_foreground_work());
}
