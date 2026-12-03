// Node's callback and rejection admission rules for the default isolate.
#include <time.h>

static tsv host_process;
static tswatchpoint process_emit_cell;
static bool host_exiting;
static int host_exit_code;
static bool host_exit_code_set;
static bool host_ignore_unhandled_rejections;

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

static tsv host_emit(const char *event, const tsv *args, uint64_t count) {
  tsv name = from_str(ascii(event));
  if (process_emit_cell.valid)
    return emit_native_event(host_process, name, args, count);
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
  if (is_str(value) && as_str(value)->len) {
    double converted = to_number(value);
    if (!isnan(converted))
      value = from_d(converted);
  }
  if (!is_num(value)) {
    node_invalid_type("The \"code\" argument must be of type number", value);
    return false;
  }
  double number = to_d(value);
  if (!isfinite(number) || trunc(number) != number) {
    node_out_of_range("code", "an integer", value);
    return false;
  }
  if (fabs(number) > MAX_SAFE_LENGTH) {
    node_out_of_range("code", ">= -9007199254740991 && <= 9007199254740991",
                      value);
    return false;
  }
  host_exit_code = to_int32(number);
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

static void dispatch_uncaught(tspending_exception exception,
                              tsuncaught_kind kind) {
  bool rejection = kind == UNCAUGHT_REJECTION ||
                   kind == UNCAUGHT_SYNTHETIC_REJECTION ||
                   kind == UNCAUGHT_MODULE;
  tsv args[] = {
      exception.value,
      from_str(ascii(rejection ? "unhandledRejection" : "uncaughtException"))};
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, args, 2, HEAP_ROOT_BOXED);
  tsv result = host_emit("uncaughtExceptionMonitor", args, 2);
  if (result != TSV_EXCEPTION)
    result = host_emit("uncaughtException", args, 2);
  tsllvm_rt_heap_pop_roots(&roots);
  if (result == TSV_EXCEPTION)
    tsllvm_rt_report_exception();
  if (result == TSV_FALSE) {
    if (kind == UNCAUGHT_SYNTHETIC_REJECTION)
      fatal_rejection(exception.value);
    restore_pending_exception(exception);
    if (kind == UNCAUGHT_MODULE)
      tsllvm_rt_report_esm_exception();
    if (kind == UNCAUGHT_REJECTION)
      report_rejection_exception();
    if (kind == UNCAUGHT_MICROTASK)
      report_microtask_exception();
    tsllvm_rt_report_exception();
  }
}

static void host_uncaught(tsuncaught_kind kind) {
  dispatch_uncaught(take_pending_exception(), kind);
}

typedef struct {
  tsjob job;
  tsv callback;
  uint64_t count;
  tsv args[];
} tscallback_job;

static void run_callback_job(tsjob *job, tsuncaught_kind kind) {
  tscallback_job *callback = (tscallback_job *)job;
  bool tick_scope = RT_LINKED(TSLLVM_LINK_STACKS) && kind == UNCAUGHT_CALLBACK;
  tsstack_frame scope;
  if (tick_scope)
    tsllvm_rt_stack_enter(&scope, (const void *)&node_process_ticks,
                          TSV_UNDEFINED);
  tsv result = call_js(callback->callback, TSV_UNDEFINED, callback->args,
                       callback->count);
  if (tick_scope)
    tsllvm_rt_stack_leave(&scope);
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

typedef struct {
  tsrejection *first, *last;
} tsrejections;

struct tsrejection {
  tsrejection *prev, *next;
  tsrejections *queue;
  tspromise *promise;
  uint64_t id;
};

// Swap queues at admission so reentrant listeners can only cancel reports
// in the new pending queue. The collector traces both queues.
static tsrejections unhandled_queues[2], handled_rejections;
static tsrejections *unhandled_rejections = &unhandled_queues[0];
static tsrejections *reporting_rejections = &unhandled_queues[1];
// Cancellation must leave the checkpoint pending even when the queue empties.
static bool rejection_checkpoint_pending;
static uint64_t rejection_id;

static tsrejection *append_rejection(tsrejections *list, tspromise *promise,
                                     uint64_t id) {
  tsrejection *entry = xrealloc(NULL, sizeof *entry);
  *entry = (tsrejection){
      .prev = list->last, .queue = list, .promise = promise, .id = id};
  if (list->last)
    list->last->next = entry;
  else
    list->first = entry;
  list->last = entry;
  return entry;
}

static void remove_rejection(tsrejection *entry) {
  tsrejections *list = entry->queue;
  if (entry->prev)
    entry->prev->next = entry->next;
  else
    list->first = entry->next;
  if (entry->next)
    entry->next->prev = entry->prev;
  else
    list->last = entry->prev;
  free(entry);
}

static void note_rejection(tspromise *promise, bool handled) {
  if (!handled) {
    promise->host_rejection.pending_rejection =
        append_rejection(unhandled_rejections, promise, ++rejection_id);
    rejection_checkpoint_pending = true;
  } else if (promise->reported) {
    append_rejection(&handled_rejections, promise,
                     promise->host_rejection.rejection_id);
  } else {
    tsrejection *entry = promise->host_rejection.pending_rejection;
    if (entry && entry->queue == unhandled_rejections) {
      promise->host_rejection.pending_rejection = NULL;
      remove_rejection(entry);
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
    tsrejection *entry = handled_rejections.first;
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
    remove_rejection(entry);
    delivered = true;
  }
  tsrejections *batch = unhandled_rejections;
  unhandled_rejections = reporting_rejections;
  reporting_rejections = batch;
  rejection_checkpoint_pending = false;
  while (batch->first) {
    tsrejection *entry = batch->first;
    tspromise *promise = entry->promise;
    promise->host_rejection.rejection_id = entry->id;
    promise->reported = true;
    tsv args[] = {promise->value, boxed_object(promise)};
    tsv result = host_emit("unhandledRejection", args, 2);
    if (result == TSV_EXCEPTION)
      host_uncaught(UNCAUGHT_CALLBACK);
    else if (result == TSV_FALSE && !host_ignore_unhandled_rejections) {
      bool synthetic = !is_error(args[0]);
      dispatch_uncaught(
          (tspending_exception){synthetic ? rejection_error(args[0]) : args[0],
                                NULL},
          synthetic ? UNCAUGHT_SYNTHETIC_REJECTION : UNCAUGHT_REJECTION);
    }
    remove_rejection(entry);
    delivered = true;
  }
  return delivered;
}

static void microtask_checkpoint(void) {
  drain_jobs(&microtasks);
  weak_clear_kept();
}

static void checkpoint(bool batch) {
  if (!next_ticks.first &&
      (!batch || (!rejection_checkpoint_pending && !handled_rejections.first)))
    microtask_checkpoint();
  do {
    drain_jobs(&next_ticks);
    microtask_checkpoint();
  } while (next_ticks.first || process_rejections());
#ifdef TSLLVM_HEAP_CENSUS
  ++census_turn;
#endif
}

#include "tsllvm_finalization_jobs.c"
// Optional native providers expose completed jobs to this isolate. They
// publish only native data and may never enter JavaScript on their threads.
static tsjob *(*host_poll)(int timeout);

static void run_host_completions(int timeout) {
  tsjob *batch = host_poll(timeout);
  while (batch) {
    tsjob *job = batch;
    batch = batch->next;
    host_deliver_request(job);
    checkpoint(false);
  }
}

#include "tsllvm_timers.c"

#include "tsllvm_async_registry.c"

static void module_entry_delivery(void *target, bool rejected, tsv value) {
  (void)target;
  if (rejected)
    dispatch_uncaught((tspending_exception){value, NULL}, UNCAUGHT_MODULE);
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
