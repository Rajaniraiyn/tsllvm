// POSIX host queries. Each call samples the current OS state.
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <pwd.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/utsname.h>
#ifdef __linux__
#include <netpacket/packet.h>
#include <sys/sysinfo.h>
#endif

#define NODE_OS_NATIVE(name)                                                   \
  static tsv node_os_##name(                                                   \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t n __attribute__((unused)), NATIVE_NEW_TARGET)

static const char *node_host_arch(void) {
#if defined(__x86_64__)
  return "x64";
#elif defined(__aarch64__)
  return "arm64";
#elif defined(__i386__)
  return "ia32";
#elif defined(__arm__)
  return "arm";
#elif defined(__riscv) && __riscv_xlen == 64
  return "riscv64";
#elif defined(__s390x__)
  return "s390x";
#elif defined(__powerpc64__)
  return "ppc64";
#elif defined(__loongarch64)
  return "loong64";
#else
  return "unknown";
#endif
}

static const char *node_host_platform(void) {
#if defined(__ANDROID__)
  return "android";
#elif defined(__linux__)
  return "linux";
#elif defined(__APPLE__)
  return "darwin";
#elif defined(__FreeBSD__)
  return "freebsd";
#elif defined(__OpenBSD__)
  return "openbsd";
#elif defined(__sun)
  return "sunos";
#elif defined(_AIX)
  return "aix";
#else
  return "unknown";
#endif
}

static tsv node_os_text(const char *text) {
  return from_str(decode_utf8((const uint8_t *)text, strlen(text)));
}

static tsv node_os_system_error(int error_number, const char *operation) {
  tsnode_errno detail = node_fs_errno(error_number);
  tsv info = tsllvm_rt_object_new();
  tsv errno_value = from_d(-error_number);
  tsv code = from_str(ascii(detail.name));
  tsv syscall_name = from_str(ascii(operation));
  define(as_object(info), ascii("errno"), errno_value, DATA_PROPERTY);
  define(as_object(info), ascii("code"), code, DATA_PROPERTY);
  define(as_object(info), key_message(), from_str(ascii(detail.description)),
         DATA_PROPERTY);
  define(as_object(info), ascii("syscall"), syscall_name, DATA_PROPERTY);

  char message[220];
  snprintf(message, sizeof message,
           "A system error occurred: %s returned %s (%s)", operation,
           detail.name, detail.description);
  node_error_ascii("Error", "ERR_SYSTEM_ERROR", message);
  tsv error = tsllvm_rt_take_exception();
  tsobject *object = as_object(error);
  define(object, key_name(), from_str(ascii("SystemError")),
         WRITABLE | CONFIGURABLE);
  define(object, ascii("info"), info, DATA_PROPERTY);
  define(object, ascii("errno"), errno_value, DATA_PROPERTY);
  define(object, ascii("syscall"), syscall_name, DATA_PROPERTY);
  tsllvm_rt_raise(error);
  return TSV_EXCEPTION;
}

NODE_OS_NATIVE(arch) { return from_str(ascii(node_host_arch())); }
NODE_OS_NATIVE(platform) { return from_str(ascii(node_host_platform())); }
NODE_OS_NATIVE(endianness) {
  return from_str(ascii(NATIVE_LITTLE_ENDIAN ? "LE" : "BE"));
}

#define NODE_OS_UNAME(method, field)                                           \
  NODE_OS_NATIVE(method) {                                                     \
    struct utsname info;                                                       \
    return uname(&info) < 0 ? node_os_system_error(errno, "uv_os_uname")       \
                            : node_os_text(info.field);                        \
  }
NODE_OS_UNAME(hostname, nodename)
NODE_OS_UNAME(machine, machine)
NODE_OS_UNAME(release, release)
NODE_OS_UNAME(type, sysname)
NODE_OS_UNAME(version, version)
#undef NODE_OS_UNAME

NODE_OS_NATIVE(tmpdir) {
  const char *path = getenv("TMPDIR");
  if (!path || !*path)
    path = getenv("TMP");
  if (!path || !*path)
    path = getenv("TEMP");
  if (!path || !*path)
    path = "/tmp";
  size_t length = strlen(path);
  if (length > 1 && path[length - 1] == '/')
    --length;
  return from_str(decode_utf8((const uint8_t *)path, length));
}

static int node_os_passwd(struct passwd *entry, char **storage) {
  long hint = sysconf(_SC_GETPW_R_SIZE_MAX);
  size_t size = hint > 0 ? (size_t)hint : 1024;
  struct passwd *out;
  int status;
  do {
    *storage = xrealloc(*storage, size);
    status = getpwuid_r(geteuid(), entry, *storage, size, &out);
    size *= 2;
  } while (status == ERANGE);
  return status ? status : out ? 0 : ENOENT;
}

NODE_OS_NATIVE(homedir) {
  const char *directory = getenv("HOME");
  if (directory)
    return node_os_text(directory);
  struct passwd user;
  char *storage = NULL;
  int error = node_os_passwd(&user, &storage);
  tsv result = error ? node_os_system_error(error, "uv_os_homedir")
                     : node_os_text(user.pw_dir);
  free(storage);
  return result;
}

static tsv node_os_user_field(const char *field, bool binary) {
  if (!field)
    return TSV_NULL;
  if (!binary)
    return node_os_text(field);
  size_t length = strlen(field);
  tsv bytes = node_buffer_allocated(length, false);
  if (bytes != TSV_EXCEPTION && length)
    memcpy(typed_array_address(node_uint8_view(bytes), 0), field, length);
  return bytes;
}

NODE_OS_NATIVE(userInfo) {
  tsv options = array_argument(args, n, 0);
  tsv encoding = is_object(options) ? get_property(options, ascii("encoding"))
                                    : TSV_UNDEFINED;
  if (encoding == TSV_EXCEPTION)
    return encoding;
  bool binary = codec_matches(encoding, "buffer");
  struct passwd info;
  char *storage = NULL;
  int error = node_os_passwd(&info, &storage);
  if (error) {
    free(storage);
    return node_os_system_error(error, "uv_os_get_passwd");
  }
  tsv result = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsobject *object = as_object(result);
  define(object, ascii("uid"), from_d(info.pw_uid), DATA_PROPERTY);
  define(object, ascii("gid"), from_d(info.pw_gid), DATA_PROPERTY);
  const char *const names[] = {"username", "homedir", "shell"};
  const char *values[] = {info.pw_name, info.pw_dir, info.pw_shell};
  for (size_t i = 0; i < sizeof names / sizeof *names; ++i) {
    tsv value = node_os_user_field(values[i], binary);
    if (value == TSV_EXCEPTION) {
      result = value;
      break;
    }
    define(object, ascii(names[i]), value, DATA_PROPERTY);
  }
  free(storage);
  return result;
}

NODE_OS_NATIVE(availableParallelism) {
#ifdef SYS_sched_getaffinity
  size_t size = 128;
  while (size <= (1U << 20)) {
    uint8_t *mask = xrealloc(NULL, size);
    long used = syscall(SYS_sched_getaffinity, 0, size, mask);
    int error = errno;
    if (used >= 0) {
      uint64_t cpus = 0;
      for (long i = 0; i < used; ++i)
        cpus += __builtin_popcount(mask[i]);
      free(mask);
      if (cpus)
        return from_d((double)cpus);
      break;
    }
    free(mask);
    if (error != EINVAL)
      break;
    size *= 2;
  }
#endif
  long cpus = sysconf(_SC_NPROCESSORS_ONLN);
  return from_d(cpus > 0 ? cpus : 1);
}

static uint64_t node_os_memory(bool available) {
#ifdef __linux__
  FILE *memory = fopen("/proc/meminfo", "r");
  if (memory) {
    char line[128];
    uint64_t found = 0;
    const char *key = available ? "MemAvailable:" : "MemTotal:";
    size_t length = strlen(key);
    while (fgets(line, sizeof line, memory)) {
      if (strncmp(line, key, length) == 0 &&
          sscanf(line + length, "%" SCNu64, &found) == 1) {
        fclose(memory);
        return found * 1024;
      }
    }
    fclose(memory);
  }
  struct sysinfo info;
  if (sysinfo(&info) == 0)
    return (uint64_t)(available ? info.freeram : info.totalram) * info.mem_unit;
#endif
  long pages = sysconf(available ? _SC_AVPHYS_PAGES : _SC_PHYS_PAGES);
  long size = sysconf(_SC_PAGESIZE);
  return pages > 0 && size > 0 ? (uint64_t)pages * size : 0;
}

NODE_OS_NATIVE(freemem) { return from_d((double)node_os_memory(true)); }
NODE_OS_NATIVE(totalmem) { return from_d((double)node_os_memory(false)); }

NODE_OS_NATIVE(loadavg) {
  double averages[3] = {0};
#ifdef __linux__
  FILE *input = fopen("/proc/loadavg", "r");
  if (input) {
    int fields =
        fscanf(input, "%lf %lf %lf", &averages[0], &averages[1], &averages[2]);
    fclose(input);
    if (fields != 3)
      memset(averages, 0, sizeof averages);
  }
#else
  getloadavg(averages, 3);
#endif
  tsv result = tsllvm_rt_array_new();
  for (unsigned i = 0; i < 3; ++i)
    tsllvm_rt_array_append(result, from_d(averages[i]));
  return result;
}

NODE_OS_NATIVE(uptime) {
  struct timespec age;
#ifdef CLOCK_BOOTTIME
  clockid_t source = CLOCK_BOOTTIME;
#else
  clockid_t source = CLOCK_MONOTONIC;
#endif
  if (clock_gettime(source, &age) < 0)
    return node_os_system_error(errno, "uv_uptime");
  return from_d(age.tv_sec + age.tv_nsec / 1000000000.0);
}

static bool node_os_int(tsv value, const char *label, int min, int max,
                        int *out) {
  if (!is_num(value)) {
    char message[96];
    snprintf(message, sizeof message,
             "The \"%s\" argument must be of type number", label);
    node_invalid_type(message, value);
    return false;
  }
  double number = to_d(value);
  if (!isfinite(number) || trunc(number) != number) {
    node_out_of_range(label, "an integer", value);
    return false;
  }
  if (number < min || number > max) {
    char range[64];
    snprintf(range, sizeof range, ">= %d && <= %d", min, max);
    node_out_of_range(label, range, value);
    return false;
  }
  *out = (int)number;
  return true;
}

NODE_OS_NATIVE(getPriority) {
  tsv arg = array_argument(args, n, 0);
  int pid = 0;
  if (arg != TSV_UNDEFINED &&
      !node_os_int(arg, "pid", INT32_MIN, INT32_MAX, &pid))
    return TSV_EXCEPTION;
  errno = 0;
  int priority = getpriority(PRIO_PROCESS, (id_t)pid);
  return errno ? node_os_system_error(errno, "uv_os_getpriority")
               : from_d(priority);
}

NODE_OS_NATIVE(setPriority) {
  tsv pid_arg = array_argument(args, n, 0),
      priority_arg = array_argument(args, n, 1);
  if (priority_arg == TSV_UNDEFINED) {
    priority_arg = pid_arg;
    pid_arg = from_d(0);
  }
  int pid, priority;
  if (!node_os_int(pid_arg, "pid", INT32_MIN, INT32_MAX, &pid) ||
      !node_os_int(priority_arg, "priority", -20, 19, &priority))
    return TSV_EXCEPTION;
  return setpriority(PRIO_PROCESS, (id_t)pid, priority) < 0
             ? node_os_system_error(errno, "uv_os_setpriority")
             : TSV_UNDEFINED;
}

NODE_OS_NATIVE(toPrimitive) {
  return call_js(capture_slot(self, 0)->value, TSV_UNDEFINED, NULL, 0);
}

static void node_os_value_methods(tsv module) {
  static const char *const names[] = {"arch",       "availableParallelism",
                                      "endianness", "freemem",
                                      "homedir",    "hostname",
                                      "platform",   "release",
                                      "tmpdir",     "totalmem",
                                      "type",       "uptime",
                                      "version",    "machine"};
  for (size_t i = 0; i < sizeof names / sizeof *names; ++i) {
    tsv fn = get_property(module, ascii(names[i]));
    tsv coerce =
        tsllvm_rt_closure(node_os_toPrimitive, from_str(empty_string()),
                          from_str(native_source()), 0, 0, 1);
    capture_slot(coerce, 0)->value = fn;
    define(as_object(fn), well_known_toPrimitive(), coerce, DATA_PROPERTY);
  }
}

#include "tsllvm_node_os_cpus.c"
#include "tsllvm_node_os_network.c"
#undef NODE_OS_NATIVE

static tsv node_os_constants(void) {
  tsv constants = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsv dlopen_flags = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsv errors = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsv signals = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsv priority = object_new(TSV_NULL, TSV_HEAP_OBJECT);
#define OS_DLOPEN(name)                                                        \
  define(as_object(dlopen_flags), ascii(#name), from_d(name), ENUMERABLE);
#define OS_ERRNO(name)                                                         \
  define(as_object(errors), ascii(#name), from_d(name), ENUMERABLE);
#define OS_SIGNALS(name)                                                       \
  define(as_object(signals), ascii(#name), from_d(name), ENUMERABLE);
#include "tsllvm_node_os_constants.def"
#undef OS_DLOPEN
#undef OS_ERRNO
#undef OS_SIGNALS

  static const struct {
    const char *name;
    int value;
  } priorities[] = {{"PRIORITY_LOW", 19},   {"PRIORITY_BELOW_NORMAL", 10},
                    {"PRIORITY_NORMAL", 0}, {"PRIORITY_ABOVE_NORMAL", -7},
                    {"PRIORITY_HIGH", -14}, {"PRIORITY_HIGHEST", -20}};
  for (size_t i = 0; i < sizeof priorities / sizeof *priorities; ++i)
    define(as_object(priority), ascii(priorities[i].name),
           from_d(priorities[i].value), ENUMERABLE);
  tsobject *object = as_object(constants);
  define(object, ascii("UV_UDP_REUSEADDR"), from_d(4), ENUMERABLE);
  define(object, ascii("dlopen"), dlopen_flags, ENUMERABLE);
  define(object, ascii("errno"), errors, ENUMERABLE);
  define(object, ascii("signals"), signals, ENUMERABLE);
  define(object, ascii("priority"), priority, ENUMERABLE);
  return constants;
}
