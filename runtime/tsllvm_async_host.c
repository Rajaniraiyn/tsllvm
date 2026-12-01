// Node's callback and rejection admission rules for the default isolate.
#include <time.h>

static tsv host_process;
static tswatchpoint process_emit_cell;
static bool host_exiting;
static int host_exit_code;
static bool host_exit_code_set;

typedef struct tslistener {
  struct tslistener *next;
  tsv event, callback;
  bool once, fired;
} tslistener;

static tslistener *listeners;

static bool same_event(tsv left, tsv right) {
  return left == right ||
         (is_str(left) && is_str(right) && str_eq(as_str(left), as_str(right)));
}

static void unlink_listener(tslistener *listener) {
  tslistener **link = &listeners;
  while (*link && *link != listener)
    link = &(*link)->next;
  if (*link)
    *link = listener->next;
}

static tsv emit_process(tsv event, const tsv *args, uint64_t count) {
  size_t size = 0;
  for (tslistener *item = listeners; item; item = item->next)
    size += same_event(item->event, event);
  if (!size)
    return TSV_FALSE;
  tslistener **snapshot = xrealloc(NULL, size * sizeof *snapshot);
  size_t used = 0;
  for (tslistener *item = listeners; item; item = item->next)
    if (same_event(item->event, event))
      snapshot[used++] = item;
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, snapshot, used, HEAP_ROOT_RAW);
  tsv result = TSV_TRUE;
  for (size_t i = 0; i < size; ++i) {
    tslistener *item = snapshot[i];
    if (item->fired)
      continue;
    if (item->once) {
      unlink_listener(item);
      item->fired = true;
    }
    result = call_js(item->callback, host_process, args, count);
    if (result == TSV_EXCEPTION)
      break;
  }
  tsllvm_rt_heap_pop_roots(&roots);
  free(snapshot);
  return result == TSV_EXCEPTION ? result : TSV_TRUE;
}

static tsv invalid_callback(tsv callback, const char *label) {
  tsstr *actual;
  if (callback == TSV_UNDEFINED || callback == TSV_NULL)
    actual = diagnostic_value(callback);
  else if (is_num(callback))
    actual = str_concat(ascii("type number ("), num_to_str(to_d(callback))),
    actual = str_concat(actual, ascii(")"));
  else if (callback == TSV_TRUE || callback == TSV_FALSE)
    actual = ascii(callback == TSV_TRUE ? "type boolean (true)"
                                        : "type boolean (false)");
  else if (is_str(callback))
    actual = str_concat(ascii("type string ('"), as_str(callback)),
    actual = str_concat(actual, ascii("')"));
  else
    actual =
        ascii(is_object(callback) ? "an instance of Object" : "type symbol");
  PROPERTY_ERROR(ascii("The \""), ascii(label),
                 ascii("\" argument must be of type function. Received "),
                 actual);
  tsv error = tsllvm_rt_take_exception();
  define(as_object(error), ascii("code"),
         from_str(ascii("ERR_INVALID_ARG_TYPE")), DATA_PROPERTY);
  tsllvm_rt_raise(error);
  return TSV_EXCEPTION;
}

static tsv add_listener(tsv receiver, const tsv *args, uint64_t count,
                        bool once, bool prepend) {
  tsv callback = tsllvm_rt_arg(args, count, 1);
  if (!is_function(callback))
    return invalid_callback(callback, "listener");
  tsv event = tsllvm_rt_property_key(tsllvm_rt_arg(args, count, 0));
  if (event == TSV_EXCEPTION)
    return event;
  tslistener **tail = &listeners;
  if (!prepend)
    while (*tail)
      tail = &(*tail)->next;
  tslistener *item = heap_alloc_layout(sizeof *item, HEAP_LISTENER);
  *item = (tslistener){
      .next = *tail, .event = event, .callback = callback, .once = once};
  *tail = item;
  return receiver;
}

PROMISE_NATIVE(process_on) {
  return add_listener(receiver, args, count, false, false);
}
PROMISE_NATIVE(process_once) {
  return add_listener(receiver, args, count, true, false);
}
PROMISE_NATIVE(process_prepend) {
  return add_listener(receiver, args, count, false, true);
}
PROMISE_NATIVE(process_prepend_once) {
  return add_listener(receiver, args, count, true, true);
}

PROMISE_NATIVE(process_off) {
  tsv callback = tsllvm_rt_arg(args, count, 1);
  if (!is_function(callback))
    return invalid_callback(callback, "listener");
  tsv event = tsllvm_rt_property_key(tsllvm_rt_arg(args, count, 0));
  if (event == TSV_EXCEPTION)
    return event;
  tslistener *last = NULL;
  for (tslistener *item = listeners; item; item = item->next)
    if (same_event(item->event, event) && item->callback == callback)
      last = item;
  if (last)
    unlink_listener(last);
  return receiver;
}

PROMISE_NATIVE(process_remove_all) {
  tsv event = count ? tsllvm_rt_property_key(args[0]) : TSV_UNDEFINED;
  if (event == TSV_EXCEPTION)
    return event;
  for (tslistener *item = listeners; item; item = item->next)
    if (!count || same_event(item->event, event))
      unlink_listener(item);
  return receiver;
}

PROMISE_NATIVE(process_emit) {
  tsv event = tsllvm_rt_property_key(tsllvm_rt_arg(args, count, 0));
  if (event == TSV_EXCEPTION)
    return event;
  return emit_process(event, count ? args + 1 : NULL, count ? count - 1 : 0);
}

static tsv host_emit(const char *event, const tsv *args, uint64_t count) {
  tsv name = from_str(ascii(event));
  if (process_emit_cell.valid)
    return emit_process(name, args, count);
  if (!host_process)
    return TSV_FALSE;
  tsv emit = get_property(host_process, ascii("emit"));
  if (emit == TSV_EXCEPTION)
    return emit;
  if (!is_function(emit)) {
    type_error("process.emit is not a function");
    return TSV_EXCEPTION;
  }
  // Host events in this profile carry at most two payload values.
  tsv forwarded[] = {name, tsllvm_rt_arg(args, count, 0),
                     tsllvm_rt_arg(args, count, 1)};
  tsv result = call_js(emit, host_process, forwarded, count + 1);
  return result == TSV_EXCEPTION ? result : from_bool(truthy(result));
}

static bool set_exit_code(tsv value) {
  if (nullish(value)) {
    host_exit_code = 0;
    host_exit_code_set = false;
    return true;
  }
  if ((!is_num(value) && (!is_str(value) || !as_str(value)->len)) ||
      !isfinite(to_number(value)) ||
      trunc(to_number(value)) != to_number(value)) {
    type_error("The \"code\" argument must be of type number");
    return false;
  }
  host_exit_code = to_int32(to_number(value));
  host_exit_code_set = true;
  return true;
}

PROMISE_NATIVE(process_set_exit_code) {
  return set_exit_code(tsllvm_rt_arg(args, count, 0)) ? TSV_UNDEFINED
                                                      : TSV_EXCEPTION;
}

PROMISE_NATIVE(process_get_exit_code) {
  return host_exit_code_set ? from_d(host_exit_code) : TSV_UNDEFINED;
}

PROMISE_NATIVE(process_exit) {
  if (count && !set_exit_code(args[0]))
    return TSV_EXCEPTION;
  if (!host_exiting) {
    host_exiting = true;
    tsv status = from_d(host_exit_code);
    if (host_emit("exit", &status, 1) == TSV_EXCEPTION)
      tsllvm_rt_report_exception();
  }
  exit(host_exit_code);
}

// The Node default rejection wrapper contains only internal frames. User
// errors still go through the runtime's uncaught exception reporting.
static RT_NORETURN void fatal_rejection(tsv error) {
  CONSOLE_LINE(line);
  put_cstr(&line, "node:internal/process/promises:322\n"
                  "      new UnhandledPromiseRejection(reason);\n"
                  "      ^\n\nUnhandledPromiseRejection: ");
  tsv message = get_property(error, key_message());
  if (is_str(message))
    put_str(&line, as_str(message));
  put_cstr(&line, "\n"
                  "    at throwUnhandledRejectionsMode "
                  "(node:internal/process/promises:322:7)\n"
                  "    at processPromiseRejections "
                  "(node:internal/process/promises:405:17)\n"
                  "    at process.processTicksAndRejections "
                  "(node:internal/process/task_queues:106:37) {\n"
                  "  code: 'ERR_UNHANDLED_REJECTION'\n}\n\nNode.js v26.13.1");
  emit_line(&line, STDERR_FILENO, 0);
  dispose_line(&line);
  _Exit(1);
}

typedef enum {
  UNCAUGHT_CALLBACK,
  UNCAUGHT_MICROTASK,
  UNCAUGHT_REJECTION,
  UNCAUGHT_SYNTHETIC_REJECTION,
  UNCAUGHT_MODULE,
} tsuncaught_kind;

static void dispatch_uncaught(tsv error, const uint8_t *site,
                              tsuncaught_kind kind) {
  bool rejection = kind == UNCAUGHT_REJECTION ||
                   kind == UNCAUGHT_SYNTHETIC_REJECTION ||
                   kind == UNCAUGHT_MODULE;
  tsv args[] = {error, from_str(ascii(rejection ? "unhandledRejection"
                                                : "uncaughtException"))};
  tsv result = host_emit("uncaughtExceptionMonitor", args, 2);
  if (result != TSV_EXCEPTION)
    result = host_emit("uncaughtException", args, 2);
  if (result == TSV_EXCEPTION)
    tsllvm_rt_report_exception();
  if (result == TSV_FALSE) {
    if (kind == UNCAUGHT_SYNTHETIC_REJECTION)
      fatal_rejection(error);
    tsllvm_rt_raise_at(error, site);
    if (kind == UNCAUGHT_MODULE)
      tsllvm_rt_report_esm_exception();
    if (kind == UNCAUGHT_MICROTASK)
      report_microtask_exception();
    tsllvm_rt_report_exception();
  }
}

static void host_uncaught(tsuncaught_kind kind) {
  const uint8_t *site = exception_site();
  tsv error = tsllvm_rt_take_exception();
  dispatch_uncaught(error, site, kind);
}

typedef struct {
  tsjob job;
  tsv callback;
  uint64_t count;
  tsv args[];
} tscallback_job;

static void run_callback_job(tsjob *job, tsuncaught_kind kind) {
  tscallback_job *callback = (tscallback_job *)job;
  tsv result = call_js(callback->callback, TSV_UNDEFINED, callback->args,
                       callback->count);
  free(callback);
  if (result == TSV_EXCEPTION)
    host_uncaught(kind);
}

static void run_tick(tsjob *job) { run_callback_job(job, UNCAUGHT_CALLBACK); }

static void run_queued_microtask(tsjob *job) {
  run_callback_job(job, UNCAUGHT_MICROTASK);
}

static void enqueue_callback(tsjobs *queue, tsv fn, const tsv *args,
                             uint64_t count) {
  tscallback_job *callback =
      xrealloc(NULL, sizeof *callback + count * sizeof(tsv));
  *callback = (tscallback_job){
      .job = {.run = queue == &microtasks ? run_queued_microtask : run_tick,
              .kind = JOB_CALLBACK},
      .callback = fn,
      .count = count};
  if (count)
    memcpy(callback->args, args, count * sizeof(tsv));
  enqueue_job(queue, &callback->job);
}

typedef struct {
  tsjob job;
  tsv warning;
  const char *name;
  tsstr *message;
} tswarning;

static void run_warning(tsjob *entry) {
  tswarning *job = (tswarning *)entry;
  static bool given_hint;
  CONSOLE_LINE(line);
  char prefix[64];
  snprintf(prefix, sizeof prefix, "(node:%ld) ", (long)getpid());
  put_cstr(&line, prefix);
  put_cstr(&line, job->name);
  put_cstr(&line, ": ");
  put_str(&line, job->message);
  if (!given_hint) {
    put_cstr(&line, "\n(Use `node --trace-warnings ...` to show where the "
                    "warning was created)");
    given_hint = true;
  }
  emit_line(&line, STDERR_FILENO, 0);
  dispose_line(&line);
  tsv result = host_emit("warning", &job->warning, 1);
  free(job);
  if (result == TSV_EXCEPTION)
    host_uncaught(UNCAUGHT_CALLBACK);
}

static void enqueue_warning(const char *name, tsstr *message) {
  if (host_exiting)
    return;
  error_constructor(ERROR);
  tsv warning = make_error(ERROR, from_str(message), TSV_UNDEFINED);
  define(as_object(warning), key_name(), from_str(ascii(name)),
         WRITABLE | CONFIGURABLE);
  tswarning *job = xrealloc(NULL, sizeof *job);
  *job = (tswarning){.job = {.run = run_warning, .kind = JOB_WARNING},
                     .warning = warning,
                     .name = name,
                     .message = message};
  enqueue_job(&next_ticks, &job->job);
}

PROMISE_NATIVE(queue_microtask) {
  tsv fn = tsllvm_rt_arg(args, count, 0);
  if (!is_function(fn))
    return invalid_callback(fn, "callback");
  enqueue_callback(&microtasks, fn, NULL, 0);
  return TSV_UNDEFINED;
}

PROMISE_NATIVE(process_next_tick) {
  tsv fn = tsllvm_rt_arg(args, count, 0);
  if (!is_function(fn))
    return invalid_callback(fn, "callback");
  if (!host_exiting)
    enqueue_callback(&next_ticks, fn, args + 1, count - 1);
  return TSV_UNDEFINED;
}

typedef struct tsrejection {
  struct tsrejection *next;
  tspromise *promise;
  uint64_t id;
  bool cancelled;
} tsrejection;

typedef struct {
  tsrejection *first, *last;
} tsrejections;

static tsrejections unhandled_rejections, handled_rejections;
static uint64_t rejection_id;

static void append_rejection(tsrejections *list, tspromise *promise,
                             uint64_t id) {
  tsrejection *entry = xrealloc(NULL, sizeof *entry);
  *entry = (tsrejection){.promise = promise, .id = id};
  if (list->last)
    list->last->next = entry;
  else
    list->first = entry;
  list->last = entry;
}

static tsrejection *shift_rejection(tsrejections *list) {
  tsrejection *entry = list->first;
  list->first = entry->next;
  if (!list->first)
    list->last = NULL;
  return entry;
}

static void note_rejection(tspromise *promise, bool handled) {
  if (!handled) {
    promise->rejection_id = ++rejection_id;
    append_rejection(&unhandled_rejections, promise, rejection_id);
  } else if (promise->reported) {
    append_rejection(&handled_rejections, promise, promise->rejection_id);
  } else {
    for (tsrejection *entry = unhandled_rejections.first; entry;
         entry = entry->next)
      if (entry->promise == promise) {
        entry->cancelled = true;
        break;
      }
  }
}

static tsv rejection_error(tsv reason) {
  CONSOLE_LINE(line);
  put_cstr(&line, "This error originated either by throwing inside of an async "
                  "function without a catch block, or by rejecting a promise "
                  "which was not handled with .catch(). The promise rejected "
                  "with the reason \"");
  put_str(&line, is_array(reason) ? ascii("[object Array]")
                                  : diagnostic_value(reason));
  put_cstr(&line, "\".");
  tsstr *message = str_alloc((uint32_t)line.len);
  memcpy(message->units, line.units, line.len * sizeof(uint16_t));
  error_constructor(ERROR);
  tsv error = make_error(ERROR, from_str(message), TSV_UNDEFINED);
  dispose_line(&line);
  define(as_object(error), key_name(),
         from_str(ascii("UnhandledPromiseRejection")), WRITABLE | CONFIGURABLE);
  define(as_object(error), ascii("code"),
         from_str(ascii("ERR_UNHANDLED_REJECTION")), DATA_PROPERTY);
  return error;
}

static bool process_rejections(void) {
  bool delivered = false;
  while (handled_rejections.first) {
    tsrejection *entry = shift_rejection(&handled_rejections);
    tsv promise = boxed_object(entry->promise);
    tsv result = host_emit("rejectionHandled", &promise, 1);
    if (result == TSV_EXCEPTION)
      host_uncaught(UNCAUGHT_CALLBACK);
    if (result == TSV_FALSE) {
      char message[128];
      snprintf(
          message, sizeof message,
          "Promise rejection was handled asynchronously (rejection id: %llu)",
          (unsigned long long)entry->id);
      enqueue_warning("PromiseRejectionHandledWarning",
                      str_from_ascii(message, strlen(message)));
    }
    free(entry);
    delivered = true;
  }
  tsrejections batch = unhandled_rejections;
  unhandled_rejections = (tsrejections){0};
  while (batch.first) {
    tsrejection *entry = shift_rejection(&batch);
    tspromise *promise = entry->promise;
    if (!entry->cancelled) {
      promise->reported = true;
      tsv args[] = {promise->value, boxed_object(promise)};
      tsv result = host_emit("unhandledRejection", args, 2);
      if (result == TSV_EXCEPTION)
        host_uncaught(UNCAUGHT_CALLBACK);
      else if (result == TSV_FALSE) {
        bool synthetic = !is_error(args[0]);
        dispatch_uncaught(synthetic ? rejection_error(args[0]) : args[0], NULL,
                          synthetic ? UNCAUGHT_SYNTHETIC_REJECTION
                                    : UNCAUGHT_REJECTION);
      }
      delivered = true;
    }
    free(entry);
  }
  return delivered;
}

static void microtask_checkpoint(void) {
  drain_jobs(&microtasks);
  weak_clear_kept();
}

static void checkpoint(bool batch) {
  if (!next_ticks.first &&
      (!batch || (!unhandled_rejections.first && !handled_rejections.first)))
    microtask_checkpoint();
  do {
    drain_jobs(&next_ticks);
    microtask_checkpoint();
  } while (next_ticks.first || process_rejections());
}

#include "tsllvm_finalization_jobs.c"
// Optional native providers expose completed jobs to this isolate. They
// publish only native data and may never enter JavaScript on their threads.
static tsjob *(*host_poll)(int timeout);
static uint64_t host_request_refs;

static void run_host_completions(int timeout) {
  tsjob *batch = host_poll(timeout);
  while (batch) {
    tsjob *job = batch;
    batch = batch->next;
    --host_request_refs;
    run_job(job);
    checkpoint(false);
  }
}

#include "tsllvm_timers.c"

#include "tsllvm_async_registry.inc"

static void module_entry_delivery(void *target, bool rejected, tsv value) {
  (void)target;
  if (rejected)
    dispatch_uncaught(value, NULL, UNCAUGHT_MODULE);
}

void tsllvm_rt_module_entry(uint64_t id) {
  module_entry_record = &module_records[id];
  module_entry_evaluation = as_promise(tsllvm_rt_module_evaluate(id));
  subscribe(module_entry_evaluation, DELIVER_MODULE, module_entry_delivery,
            NULL);
}

void tsllvm_rt_async_drain(uint64_t module_entry);
static void (*dynamic_dispatcher)(uint64_t);

// Native APIs can create a Promise through a value the compiler cannot see
// statically. Activate the existing loop on first use and drain at main exit.
static void activate_dynamic_dispatcher(void) {
  if (!host_process)
    tsllvm_rt_async_install();
  dynamic_dispatcher = tsllvm_rt_async_drain;
}

void tsllvm_rt_async_drain(uint64_t module_entry) {
  dynamic_dispatcher = NULL;
  heap_begin_host_collection();
  if (module_entry)
    microtask_checkpoint();
  checkpoint(false);
  timer_loop();
  for (;;) {
    tsv status = from_d(host_exit_code);
    if (host_emit("beforeExit", &status, 1) == TSV_EXCEPTION)
      host_uncaught(UNCAUGHT_CALLBACK);
    checkpoint(false);
    if (!timer_refs && !host_request_refs)
      break;
    timer_loop();
  }
  if (!host_exit_code && module_entry_evaluation &&
      module_entry_evaluation->state == PROMISE_PENDING) {
    esm_report_unsettled(module_entry_record);
    host_exit_code = 13;
    host_exit_code_set = true;
  }
  host_exiting = true;
  tsv status = from_d(host_exit_code);
  if (host_emit("exit", &status, 1) == TSV_EXCEPTION)
    host_uncaught(UNCAUGHT_CALLBACK);
  checkpoint(false);
  dynamic_dispatcher = NULL;
  heap_report_host_collection();
  if (host_exit_code)
    exit(host_exit_code);
}
