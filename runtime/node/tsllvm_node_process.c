// Host process metadata and stdio. Environment reads/writes operate on the
// actual process environment so other native services see the same values.
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/uio.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#define NODE_PROCESS_NATIVE(name)                                              \
  static tsv node_process_##name(                                              \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t n __attribute__((unused)), NATIVE_NEW_TARGET)

static int native_argc;
static char **native_argv;
static tsv process_exec_path;
enum { PROCESS_HIGH_WATER_MARK = 65536 };

typedef struct tsstdio_chunk {
  struct tsstdio_chunk *next;
  tsv callback;
  size_t length, offset, charge;
  uint8_t bytes[];
} tsstdio_chunk;

typedef struct {
  tshost_request request;
  tshost_watch watch;
  tsjob callback_tick;
  tsv stream;
  tsstdio_chunk *first, *last, *completed, *deferred;
  tsstdio_chunk *write_cursor, *write_end;
  size_t queued_bytes;
  int fd, error;
  bool nonblocking, need_drain;
} tsstdio_output;

static tsstdio_output process_output[2];
static tsv load_node_events(void);

extern char **environ;

static char *process_os_string(tsstr *value) {
  char *bytes = xrealloc(NULL, 3 * (size_t)value->len + 1);
  size_t length = encode_units(value->units, value->len, bytes, true);
  bytes[length] = 0;
  return bytes;
}

static char *process_environment_key(tsv key) {
  if (!is_str(key))
    return NULL;
  tsstr *name = as_str(key);
  for (uint32_t i = 0; i < name->len; ++i)
    if (!name->units[i] || name->units[i] == '=')
      return NULL;
  return process_os_string(name);
}

static tsv process_environment_value(tsv key) {
  char *name = process_environment_key(key);
  if (!name)
    return TSV_UNDEFINED;
  const char *bytes = getenv(name);
  free(name);
  return bytes ? node_os_text(bytes) : TSV_UNDEFINED;
}

NODE_PROCESS_NATIVE(env_get) {
  tsv key = array_argument(args, n, 1);
  tsv value = process_environment_value(key);
  return value == TSV_UNDEFINED
             ? tsllvm_rt_object_get(array_argument(args, n, 0), key, NULL)
             : value;
}

NODE_PROCESS_NATIVE(env_has) {
  tsv key = array_argument(args, n, 1);
  if (process_environment_value(key) != TSV_UNDEFINED)
    return TSV_TRUE;
  return has_property(array_argument(args, n, 0), as_str(key));
}

NODE_PROCESS_NATIVE(env_set) {
  tsv key = array_argument(args, n, 1);
  tsv value = array_argument(args, n, 2);
  if (is_symbol(key))
    return type_error("Cannot convert a Symbol value to a string");
  tsstr *text = to_string(value);
  if (!text)
    return TSV_EXCEPTION;
  char *name = process_environment_key(key);
  if (name) {
    char *bytes = process_os_string(text);
    setenv(name, bytes, 1);
    free(bytes);
    free(name);
  }
  return TSV_TRUE;
}

NODE_PROCESS_NATIVE(env_delete) {
  char *name = process_environment_key(array_argument(args, n, 1));
  if (name) {
    unsetenv(name);
    free(name);
  }
  return TSV_TRUE;
}

NODE_PROCESS_NATIVE(env_descriptor) {
  tsv value = process_environment_value(array_argument(args, n, 1));
  if (value == TSV_UNDEFINED)
    return value;
  tsv descriptor = tsllvm_rt_object_new();
  tsobject *object = as_object(descriptor);
  define(object, ascii("value"), value, DATA_PROPERTY);
  define(object, ascii("writable"), TSV_TRUE, DATA_PROPERTY);
  define(object, ascii("enumerable"), TSV_TRUE, DATA_PROPERTY);
  define(object, ascii("configurable"), TSV_TRUE, DATA_PROPERTY);
  return descriptor;
}

NODE_PROCESS_NATIVE(env_define) {
  tsv descriptor = array_argument(args, n, 2);
  tsv writable = get_property(descriptor, ascii("writable"));
  tsv enumerable = get_property(descriptor, ascii("enumerable"));
  tsv configurable = get_property(descriptor, ascii("configurable"));
  if (writable != TSV_TRUE || enumerable != TSV_TRUE ||
      configurable != TSV_TRUE)
    return node_error_ascii(TYPE_ERROR, "ERR_INVALID_OBJECT_DEFINE_PROPERTY",
                            "'process.env' only accepts a configurable, "
                            "writable, and enumerable data descriptor");
  tsv value = get_property(descriptor, ascii("value"));
  tsv input[] = {array_argument(args, n, 0), array_argument(args, n, 1), value};
  return node_process_env_set(TSV_UNDEFINED, TSV_UNDEFINED, input, 3,
                              TSV_UNDEFINED);
}

NODE_PROCESS_NATIVE(env_keys) {
  tsv keys = tsllvm_rt_array_new();
  for (char **entry = environ; entry && *entry; ++entry) {
    const char *end = strchr(*entry, '=');
    if (end && end > *entry)
      tsllvm_rt_array_append(keys,
                             from_str(decode_utf8((const uint8_t *)*entry,
                                                  (size_t)(end - *entry))));
  }
  return keys;
}

NODE_PROCESS_NATIVE(env_prevent_extensions) {
  return node_error_ascii(TYPE_ERROR, "ERR_OPERATION_FAILED",
                          "Cannot prevent extensions");
}

static tsv process_environment(void) {
  tsv handler = tsllvm_rt_object_new();
#define ENV_METHOD(name, entry, arity)                                         \
  define(as_object(handler), ascii(#name),                                     \
         native(node_process_env_##entry, #name, arity), DATA_PROPERTY);
  ENV_METHOD(get, get, 3)
  ENV_METHOD(has, has, 2)
  ENV_METHOD(set, set, 4)
  ENV_METHOD(deleteProperty, delete, 2)
  ENV_METHOD(getOwnPropertyDescriptor, descriptor, 2)
  ENV_METHOD(defineProperty, define, 3)
  ENV_METHOD(ownKeys, keys, 1)
  ENV_METHOD(preventExtensions, prevent_extensions, 1)
#undef ENV_METHOD
  return proxy_create(tsllvm_rt_object_new(), handler);
}

static tsv process_executable(void) {
#ifdef __linux__
  size_t capacity = 256;
  char *bytes = NULL;
  for (;;) {
    bytes = xrealloc(bytes, capacity);
    ssize_t count = readlink("/proc/self/exe", bytes, capacity);
    if (count < 0) {
      free(bytes);
      break;
    }
    if ((size_t)count < capacity) {
      tsv value = from_str(decode_utf8((const uint8_t *)bytes, count));
      free(bytes);
      return value;
    }
    capacity *= 2;
  }
#endif
#ifdef __APPLE__
  uint32_t capacity = 256;
  char *bytes = NULL;
  do {
    bytes = xrealloc(bytes, capacity);
  } while (_NSGetExecutablePath(bytes, &capacity) != 0);
  char *resolved = realpath(bytes, NULL);
  tsv value = node_os_text(resolved ? resolved : bytes);
  free(resolved);
  free(bytes);
  return value;
#else
  return native_argc && native_argv ? node_os_text(native_argv[0])
                                    : from_str(empty_string());
#endif
}

void tsllvm_rt_process_entry(tsv entry) {
  if (!host_process)
    return;
  tsv result = tsllvm_rt_array_new();
  tsllvm_rt_array_append(result, process_exec_path);
  if (entry != TSV_UNDEFINED)
    tsllvm_rt_array_append(result, entry);
  for (int i = 1; i < native_argc; ++i)
    tsllvm_rt_array_append(result, node_os_text(native_argv[i]));
  define(as_object(host_process), ascii("argv"), result, DATA_PROPERTY);
}

NODE_PROCESS_NATIVE(cwd) {
  return node_string_or_exception(node_path_workdir());
}

static struct timespec process_high_resolution_time(void) {
  struct timespec stamp = {0};
  clock_gettime(CLOCK_MONOTONIC, &stamp);
  return stamp;
}

NODE_PROCESS_NATIVE(hrtime_bigint) {
  struct timespec stamp = process_high_resolution_time();
  return big_from_u64((uint64_t)stamp.tv_sec * 1000000000 + stamp.tv_nsec);
}

NODE_PROCESS_NATIVE(hrtime) {
  struct timespec stamp = process_high_resolution_time();
  double seconds = stamp.tv_sec, nanos = stamp.tv_nsec;
  tsv previous = array_argument(args, n, 0);
  if (previous != TSV_UNDEFINED) {
    tsv array = is_array_exotic(previous, "IsArray");
    if (array == TSV_EXCEPTION)
      return array;
    if (!truthy(array))
      return node_invalid_type(
          "The \"time\" argument must be an instance of Array", previous);
    tsv length = get_property(previous, key_length());
    if (length == TSV_EXCEPTION)
      return length;
    if (!strict_eq(length, from_d(2)))
      return node_out_of_range("time", "2", length);
    double value;
    if (!numeric_value(indexed_get(previous, 0, false), &value))
      return TSV_EXCEPTION;
    seconds -= value;
    if (!numeric_value(indexed_get(previous, 1, false), &value))
      return TSV_EXCEPTION;
    nanos -= value;
    if (nanos < 0) {
      --seconds;
      nanos += 1000000000;
    }
  }
  tsv result = tsllvm_rt_array_new();
  tsllvm_rt_array_append(result, from_d(seconds));
  tsllvm_rt_array_append(result, from_d(nanos));
  return result;
}

static int stdio_write_bytes(tsstdio_output *output, const uint8_t *bytes,
                             size_t length, size_t *offset, bool once) {
  while (*offset < length) {
    ssize_t count = write(output->fd, bytes + *offset, length - *offset);
    if (count < 0 && errno == EINTR)
      continue;
    if (count <= 0)
      return count < 0 ? errno : EIO;
    *offset += count;
    if (once)
      break;
  }
  return 0;
}

static int stdio_wait_writable(tsstdio_output *output) {
  int error = host_start_provider();
  if (error)
    return error;
  return host_watch_fd(&output->watch, output->fd, true, &output->request, NULL,
                       0)
             ? 0
             : errno;
}

static void stdio_call(tsv callback, tsv error) {
  if (is_function(callback) &&
      call_js(callback, TSV_UNDEFINED, &error, 1) == TSV_EXCEPTION)
    host_uncaught(UNCAUGHT_CALLBACK);
}

static int stdio_write_group(tsstdio_output *output, bool once) {
  // POSIX guarantees at least 16 vectors. A long group can stay pending
  // across several writes while retaining one callback boundary.
  struct iovec vectors[16];
  while (output->write_cursor) {
    size_t count = 0;
    for (tsstdio_chunk *chunk = output->write_cursor;
         count < sizeof vectors / sizeof *vectors; chunk = chunk->next) {
      if (chunk->offset < chunk->length)
        vectors[count++] = (struct iovec){chunk->bytes + chunk->offset,
                                          chunk->length - chunk->offset};
      if (chunk == output->write_end)
        break;
    }
    ssize_t written = count ? writev(output->fd, vectors, (int)count) : 0;
    if (written < 0 && errno == EINTR)
      continue;
    if (written < 0)
      return errno;
    if (!written && count)
      return EIO;
    while (output->write_cursor) {
      tsstdio_chunk *chunk = output->write_cursor;
      size_t remaining = chunk->length - chunk->offset;
      if ((size_t)written < remaining) {
        chunk->offset += (size_t)written;
        break;
      }
      written -= (ssize_t)remaining;
      output->write_cursor = chunk == output->write_end ? NULL : chunk->next;
    }
    if (once)
      break;
  }
  return 0;
}

static tsstdio_chunk *stdio_retire_group(tsstdio_output *output) {
  tsstdio_chunk *finished = output->first;
  output->first = output->write_end->next;
  output->write_end->next = NULL;
  if (!output->first)
    output->last = NULL;
  output->write_cursor = output->first;
  output->write_end = output->last;
  for (const tsstdio_chunk *chunk = finished; chunk; chunk = chunk->next)
    output->queued_bytes -= chunk->charge;
  return finished;
}

static void stdio_after_write(tsstdio_output *output, tsstdio_chunk **group) {
  if (!output->error && !output->queued_bytes && output->need_drain) {
    output->need_drain = false;
    if (event_emit_with_type(output->stream, from_str(ascii("drain")), NULL,
                             0) == TSV_EXCEPTION)
      host_uncaught(UNCAUGHT_CALLBACK);
  }
  while (*group) {
    tsstdio_chunk *chunk = *group;
    stdio_call(chunk->callback, TSV_NULL);
    *group = chunk->next;
    free(chunk);
  }
}

static void stdio_deferred_callbacks(tsjob *job) {
  tsstdio_output *output =
      (tsstdio_output *)((char *)job - offsetof(tsstdio_output, callback_tick));
  stdio_after_write(output, &output->deferred);
}

static void stdio_complete(tsjob *job) {
  tsstdio_output *output = (tsstdio_output *)job;
  int error = stdio_write_group(output, false);
  if (!error) {
    output->completed = stdio_retire_group(output);
    if (output->first) {
      // Try the buffered group before delivering the active callback. A
      // synchronous buffered completion defers its own callbacks to a tick.
      error = stdio_write_group(output, true);
      if (!error && !output->write_cursor) {
        output->deferred = stdio_retire_group(output);
        enqueue_job(&next_ticks, &output->callback_tick);
      }
    }
  }
  if (output->write_cursor &&
      (!error || error == EAGAIN || error == EWOULDBLOCK))
    error = stdio_wait_writable(output);
  output->error = error;
  if (output->completed)
    stdio_after_write(output, &output->completed);
  if (error) {
    node_errno_exception(error, "write", NULL, NULL);
    tsv reason = tsllvm_rt_take_exception();
    tsheap_roots roots;
    tsllvm_rt_heap_push_roots(&roots, &reason, 1, HEAP_ROOT_BOXED);
    while (output->first) {
      tsstdio_chunk *chunk = output->first;
      output->queued_bytes -= chunk->charge;
      stdio_call(chunk->callback, reason);
      output->first = chunk->next;
      free(chunk);
    }
    output->last = NULL;
    output->write_cursor = output->write_end = NULL;
    output->need_drain = false;
    if (event_emit_with_type(output->stream, from_str(ascii("error")), &reason,
                             1) == TSV_EXCEPTION)
      host_uncaught(UNCAUGHT_CALLBACK);
    tsllvm_rt_heap_pop_roots(&roots);
  }
}

static int stdio_submit(tsstdio_output *output, const uint8_t *bytes,
                        size_t length, tsv callback) {
  if (output->error)
    return output->error;
  size_t offset = 0;
  if (!output->first) {
    int error =
        stdio_write_bytes(output, bytes, length, &offset, output->nonblocking);
    if (!error && offset == length) {
      if (is_function(callback) && !host_exiting) {
        activate_dynamic_dispatcher();
        tsv success = TSV_NULL;
        enqueue_callback(&next_ticks, callback, &success, 1);
      }
      return 0;
    }
    if (error &&
        (!output->nonblocking || (error != EAGAIN && error != EWOULDBLOCK)))
      return error;
    error = stdio_wait_writable(output);
    if (error)
      return error;
    activate_dynamic_dispatcher();
  }
  size_t pending = length - offset;
  tsstdio_chunk *chunk = heap_alloc_external(sizeof *chunk + pending);
  *chunk = (tsstdio_chunk){
      .callback = callback, .length = pending, .charge = length};
  if (pending)
    memcpy(chunk->bytes, bytes + offset, pending);
  if (output->last) {
    output->last->next = chunk;
  } else {
    output->first = chunk;
    output->write_cursor = output->write_end = chunk;
  }
  output->last = chunk;
  output->queued_bytes += length;
  return 0;
}

static bool stdio_console_write(int fd, const char *bytes, size_t length) {
  if (fd != STDOUT_FILENO && fd != STDERR_FILENO)
    return false;
  tsstdio_output *output = &process_output[fd == STDERR_FILENO];
  if (!output->nonblocking)
    return false;
  stdio_submit(output, (const uint8_t *)bytes, length, TSV_UNDEFINED);
  return true;
}

NODE_PROCESS_NATIVE(write) {
  tsv input = array_argument(args, n, 0);
  tsv encoding = array_argument(args, n, 1);
  tsv callback = array_argument(args, n, 2);
  if (is_function(encoding)) {
    callback = encoding;
    encoding = TSV_UNDEFINED;
  }
  tsstdio_output *output =
      &process_output[capture_slot(self, 0)->value == TSV_TRUE];
  const uint8_t *bytes = NULL;
  uint8_t *owned = NULL;
  size_t length = 0;
  if (is_str(input)) {
    tsnode_encoding codec =
        truthy(encoding) ? node_buffer_encoding(encoding) : NODE_ENCODING_UTF8;
    if (!codec)
      return node_unknown_encoding(encoding);
    owned = node_buffer_encode_alloc(as_str(input), codec, &length);
    bytes = owned;
  } else if (node_uint8_view(input)) {
    tsview *view = node_uint8_view(input);
    length = typed_array_length(view);
    if (length)
      bytes = typed_array_address(view, 0);
  } else if (input == TSV_NULL) {
    return node_error_ascii(TYPE_ERROR, "ERR_STREAM_NULL_VALUES",
                            "May not write null values to stream");
  } else {
    return node_invalid_type("The \"chunk\" argument must be of type string or "
                             "an instance of Buffer or Uint8Array",
                             input);
  }
  int error = stdio_submit(output, bytes, length, callback);
  free(owned);
  if (error)
    return node_errno_exception(error, "write", NULL, NULL);
  bool ready = output->queued_bytes < PROCESS_HIGH_WATER_MARK;
  output->need_drain |= !ready;
  return from_bool(ready);
}

NODE_PROCESS_NATIVE(writable_length) {
  return from_d(
      process_output[capture_slot(self, 0)->value == TSV_TRUE].queued_bytes);
}

NODE_PROCESS_NATIVE(writable_need_drain) {
  return from_bool(
      process_output[capture_slot(self, 0)->value == TSV_TRUE].need_drain);
}

static void stdio_define_getter(tsv stream, const char *name, tscode handler,
                                bool error) {
  tsv getter = tsllvm_rt_closure(handler, from_str(ascii("get")),
                                 from_str(native_source()), 0, 0, 1);
  capture_slot(getter, 0)->value = from_bool(error);
  tsaccessor *slot = heap_alloc_layout(sizeof *slot, HEAP_ACCESSOR);
  *slot = (tsaccessor){getter, TSV_UNDEFINED};
  define(as_object(stream), ascii(name), (uintptr_t)slot, ACCESSOR);
}

static tsv process_stdio(bool error) {
  tsstdio_output *output = &process_output[error];
  if (output->stream)
    return output->stream;
  load_node_events();
  int fd = error ? STDERR_FILENO : STDOUT_FILENO;
  bool tty = isatty(fd);
  tsv stream = object_new(event_emitter_proto, TSV_HEAP_OBJECT);
  output->stream = stream;
  output->fd = fd;
  output->request.completion.run = stdio_complete;
  output->callback_tick =
      (tsjob){.run = stdio_deferred_callbacks, .kind = JOB_STDIO_CALLBACKS};
  if (emitter_initialize(stream) == TSV_EXCEPTION) {
    output->stream = 0;
    return TSV_EXCEPTION;
  }
  tsv write = tsllvm_rt_closure(node_process_write, from_str(ascii("write")),
                                from_str(native_source()), 3, 0, 1);
  capture_slot(write, 0)->value = from_bool(error);
  define(as_object(stream), ascii("write"), write, DATA_PROPERTY);
  define(as_object(stream), ascii("fd"), from_d(fd), DATA_PROPERTY);
  define(as_object(stream), ascii("writableHighWaterMark"),
         from_d(PROCESS_HIGH_WATER_MARK), DATA_PROPERTY);
  stdio_define_getter(stream, "writableLength", node_process_writable_length,
                      error);
  stdio_define_getter(stream, "writableNeedDrain",
                      node_process_writable_need_drain, error);
  if (tty)
    define(as_object(stream), ascii("isTTY"), TSV_TRUE, DATA_PROPERTY);
  struct stat status;
  if (!tty && fstat(fd, &status) == 0 &&
      (S_ISFIFO(status.st_mode) || S_ISSOCK(status.st_mode))) {
    int flags = fcntl(fd, F_GETFL);
    if (flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0) {
      output->nonblocking = true;
      console_host_write = stdio_console_write;
      struct sigaction action;
      if (sigaction(SIGPIPE, NULL, &action) == 0 &&
          action.sa_handler == SIG_DFL) {
        action.sa_handler = SIG_IGN;
        sigaction(SIGPIPE, &action, NULL);
      }
    }
  }
  return stream;
}

NODE_PROCESS_NATIVE(stdout) { return process_stdio(false); }
NODE_PROCESS_NATIVE(stderr) { return process_stdio(true); }

static void process_stream_getter(const char *name, tscode handler) {
  tsaccessor *slot = heap_alloc_layout(sizeof *slot, HEAP_ACCESSOR);
  *slot = (tsaccessor){native(handler, "get", 0), TSV_UNDEFINED};
  define(as_object(host_process), ascii(name), (uintptr_t)slot,
         ACCESSOR | ENUMERABLE | CONFIGURABLE);
}

static void init_node_process(void) {
  tsobject *process = as_object(host_process);
  process_exec_path = process_executable();
  define(process, ascii("execPath"), process_exec_path, DATA_PROPERTY);
  tsv raw = native_argc && native_argv ? node_os_text(native_argv[0])
                                       : from_str(empty_string());
  define(process, ascii("argv0"), raw, ENUMERABLE | CONFIGURABLE);
  define(process, ascii("env"), process_environment(), DATA_PROPERTY);
  define(process, ascii("pid"), from_d(getpid()), ENUMERABLE | CONFIGURABLE);
  define(process, ascii("arch"), from_str(ascii(node_host_arch())),
         ENUMERABLE | CONFIGURABLE);
  define(process, ascii("platform"), from_str(ascii(node_host_platform())),
         ENUMERABLE | CONFIGURABLE);
  define(process, ascii("cwd"), native(node_process_cwd, "wrappedCwd", 0),
         DATA_PROPERTY);
  tsv hrtime = native(node_process_hrtime, "hrtime", 1);
  define(as_object(hrtime), ascii("bigint"),
         native(node_process_hrtime_bigint, "hrtimeBigInt", 0), DATA_PROPERTY);
  define(process, ascii("hrtime"), hrtime, DATA_PROPERTY);
  process_stream_getter("stdout", node_process_stdout);
  process_stream_getter("stderr", node_process_stderr);
  tsllvm_rt_process_entry(TSV_UNDEFINED);
}

#undef NODE_PROCESS_NATIVE
