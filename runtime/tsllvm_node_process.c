// Host process metadata and stdio. Environment reads/writes operate on the
// actual process environment so other native services see the same values.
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
static tsv process_output[2];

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
    return node_error_ascii("TypeError", "ERR_INVALID_OBJECT_DEFINE_PROPERTY",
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
  return node_error_ascii("TypeError", "ERR_OPERATION_FAILED",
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

NODE_PROCESS_NATIVE(write) {
  tsv input = array_argument(args, n, 0);
  tsv encoding = array_argument(args, n, 1);
  tsv callback = array_argument(args, n, 2);
  if (is_function(encoding)) {
    callback = encoding;
    encoding = TSV_UNDEFINED;
  }
  int fd = (int)to_d(capture_slot(self, 0)->value);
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
    return node_error_ascii("TypeError", "ERR_STREAM_NULL_VALUES",
                            "May not write null values to stream");
  } else {
    return node_invalid_type("The \"chunk\" argument must be of type string or "
                             "an instance of Buffer or Uint8Array",
                             input);
  }
  bool ready = length < 65536;
  int error = 0;
  while (length) {
    ssize_t count = write(fd, bytes, length);
    if (count < 0 && errno == EINTR)
      continue;
    if (count <= 0) {
      error = count < 0 ? errno : EIO;
      break;
    }
    bytes += count;
    length -= count;
  }
  free(owned);
  if (error)
    return node_errno_exception(error, "write", NULL, NULL);
  if (is_function(callback)) {
    tsv success = TSV_NULL;
    enqueue_callback(&next_ticks, callback, &success, 1);
  }
  return from_bool(ready);
}

static tsv process_stdio(bool error) {
  if (process_output[error])
    return process_output[error];
  int fd = error ? STDERR_FILENO : STDOUT_FILENO;
  tsv stream = tsllvm_rt_object_new();
  tsv write = tsllvm_rt_closure(node_process_write, from_str(ascii("write")),
                                from_str(native_source()), 3, 0, 1);
  capture_slot(write, 0)->value = from_d(fd);
  define(as_object(stream), ascii("write"), write, DATA_PROPERTY);
  define(as_object(stream), ascii("fd"), from_d(fd), DATA_PROPERTY);
  define(as_object(stream), ascii("writableHighWaterMark"), from_d(65536),
         DATA_PROPERTY);
  if (isatty(fd))
    define(as_object(stream), ascii("isTTY"), TSV_TRUE, DATA_PROPERTY);
  return process_output[error] = stream;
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
