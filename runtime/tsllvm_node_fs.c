// Synchronous POSIX file descriptors. JavaScript conversion and error
// construction stay on the isolate thread.
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#ifdef __linux__
#include <sys/syscall.h>
#include <sys/sysmacros.h>

#include "tsllvm_linux_statx.h"
#endif

#define NODE_FS_NATIVE(name)                                                   \
  static tsv node_fs_##name(                                                   \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t n __attribute__((unused)), NATIVE_NEW_TARGET)

typedef struct {
  const char *name;
  const char *description;
} tsnode_errno;

static tsnode_errno node_fs_errno(int error) {
  switch (error) {
#define NODE_ERRNO(name, text)                                                 \
  case name:                                                                   \
    return (tsnode_errno){#name, text};
    NODE_ERRNO(EACCES, "permission denied")
    NODE_ERRNO(EAGAIN, "resource temporarily unavailable")
    NODE_ERRNO(EBADF, "bad file descriptor")
    NODE_ERRNO(EBUSY, "resource busy or locked")
    NODE_ERRNO(EEXIST, "file already exists")
    NODE_ERRNO(EFAULT, "bad address in system call argument")
    NODE_ERRNO(EFBIG, "file too large")
    NODE_ERRNO(EINTR, "interrupted system call")
    NODE_ERRNO(EINVAL, "invalid argument")
    NODE_ERRNO(EIO, "i/o error")
    NODE_ERRNO(EISDIR, "illegal operation on a directory")
    NODE_ERRNO(ELOOP, "too many symbolic links encountered")
    NODE_ERRNO(EMFILE, "too many open files")
    NODE_ERRNO(ENAMETOOLONG, "name too long")
    NODE_ERRNO(ENFILE, "file table overflow")
    NODE_ERRNO(ENODEV, "no such device")
    NODE_ERRNO(ENOENT, "no such file or directory")
    NODE_ERRNO(ENOMEM, "not enough memory")
    NODE_ERRNO(ENOSPC, "no space left on device")
    NODE_ERRNO(ENOSYS, "function not implemented")
    NODE_ERRNO(ENOTDIR, "not a directory")
    NODE_ERRNO(ENOTEMPTY, "directory not empty")
    NODE_ERRNO(ENOTSUP, "operation not supported on socket")
    NODE_ERRNO(ENXIO, "no such device or address")
    NODE_ERRNO(EOVERFLOW, "value too large for defined data type")
    NODE_ERRNO(EPERM, "operation not permitted")
    NODE_ERRNO(EPIPE, "broken pipe")
    NODE_ERRNO(EROFS, "read-only file system")
    NODE_ERRNO(ESPIPE, "invalid seek")
    NODE_ERRNO(ESRCH, "no such process")
    NODE_ERRNO(ETXTBSY, "text file is busy")
    NODE_ERRNO(EXDEV, "cross-device link not permitted")
#undef NODE_ERRNO
  default:
    return (tsnode_errno){"UNKNOWN", "unknown error"};
  }
}

static RT_COLD tsv node_fs_system_error(int error, const char *call,
                                        const char *path, const char *dest) {
  tsnode_errno detail = node_fs_errno(error);
  CONSOLE_LINE(message);
  put_cstr(&message, detail.name);
  put_cstr(&message, ": ");
  put_cstr(&message, detail.description);
  put_cstr(&message, ", ");
  put_cstr(&message, call);
  tsstr *source =
      path ? decode_utf8((const uint8_t *)path, strlen(path)) : NULL;
  tsstr *target =
      dest ? decode_utf8((const uint8_t *)dest, strlen(dest)) : NULL;
  if (source) {
    put_cstr(&message, " '");
    put_str(&message, source);
    put_unit(&message, '\'');
  }
  if (target) {
    put_cstr(&message, " -> '");
    put_str(&message, target);
    put_unit(&message, '\'');
  }
  error_constructor(ERROR);
  tsstr *text = str_alloc((uint32_t)message.len);
  memcpy(text->units, message.units, message.len * sizeof *text->units);
  dispose_line(&message);
  tsv result = make_error(ERROR, from_str(text), TSV_UNDEFINED);
  tsobject *object = as_object(result);
  define(object, ascii("errno"), from_d(-error), DATA_PROPERTY);
  define(object, ascii("code"), from_str(ascii(detail.name)), DATA_PROPERTY);
  define(object, ascii("syscall"), from_str(ascii(call)), DATA_PROPERTY);
  if (source)
    define(object, ascii("path"), from_str(source), DATA_PROPERTY);
  if (target)
    define(object, ascii("dest"), from_str(target), DATA_PROPERTY);
  tsllvm_rt_raise(result);
  return TSV_EXCEPTION;
}

static RT_COLD tsv node_fs_invalid_value(const char *name, const char *reason,
                                         tsv value) {
  CONSOLE_LINE(message);
  put_cstr(&message, strchr(name, '.') ? "The property '" : "The argument '");
  put_cstr(&message, name);
  put_cstr(&message, "' ");
  put_cstr(&message, reason);
  put_cstr(&message, ". Received ");
  put_inspect(&message, value);
  tsv error = node_error("TypeError", "ERR_INVALID_ARG_VALUE", &message);
  dispose_line(&message);
  return error;
}

static char *node_fs_path(tsv value, const char *name) {
  bool embedded_zero = false;
  char *path;
  tsview *view = node_uint8_view(value);
  if (is_str(value)) {
    tsstr *text = as_str(value);
    for (uint32_t i = 0; i < text->len; ++i)
      embedded_zero |= text->units[i] == 0;
    path = xrealloc(NULL, 3 * (size_t)text->len + 1);
    size_t length = encode_units(text->units, text->len, path, true);
    path[length] = '\0';
  } else if (view) {
    uint64_t length = typed_array_length(view);
    path = xrealloc(NULL, length + 1);
    if (length) {
      memcpy(path, typed_array_address(view, 0), length);
      embedded_zero = memchr(path, 0, length) != NULL;
    }
    path[length] = '\0';
  } else {
    char expected[128];
    snprintf(expected, sizeof expected,
             "The \"%s\" argument must be of type string or an instance of "
             "Buffer or URL",
             name);
    node_invalid_type(expected, value);
    return NULL;
  }
  if (embedded_zero) {
    free(path);
    node_fs_invalid_value(
        name, "must be a string, Uint8Array, or URL without null bytes", value);
    return NULL;
  }
  return path;
}

static bool node_fs_flags(tsv input, int *flags) {
  if (nullish(input)) {
    *flags = O_RDONLY;
    return true;
  }
  if (is_num(input)) {
    double number = to_d(input);
    if (!isfinite(number) || trunc(number) != number)
      node_out_of_range("flags", "an integer", input);
    else if (number < INT32_MIN || number > INT32_MAX)
      node_out_of_range("flags", ">= -2147483648 && <= 2147483647", input);
    else {
      *flags = (int)number;
      return true;
    }
    return false;
  }
  static const struct {
    const char *name;
    int flags;
  } choices[] = {
      {"r", O_RDONLY},
      {"r+", O_RDWR},
      {"rs", O_RDONLY | O_SYNC},
      {"sr", O_RDONLY | O_SYNC},
      {"rs+", O_RDWR | O_SYNC},
      {"sr+", O_RDWR | O_SYNC},
      {"w", O_CREAT | O_TRUNC | O_WRONLY},
      {"w+", O_CREAT | O_TRUNC | O_RDWR},
      {"wx", O_CREAT | O_TRUNC | O_WRONLY | O_EXCL},
      {"xw", O_CREAT | O_TRUNC | O_WRONLY | O_EXCL},
      {"wx+", O_CREAT | O_TRUNC | O_RDWR | O_EXCL},
      {"xw+", O_CREAT | O_TRUNC | O_RDWR | O_EXCL},
      {"a", O_CREAT | O_APPEND | O_WRONLY},
      {"a+", O_CREAT | O_APPEND | O_RDWR},
      {"ax", O_CREAT | O_APPEND | O_WRONLY | O_EXCL},
      {"xa", O_CREAT | O_APPEND | O_WRONLY | O_EXCL},
      {"ax+", O_CREAT | O_APPEND | O_RDWR | O_EXCL},
      {"xa+", O_CREAT | O_APPEND | O_RDWR | O_EXCL},
      {"as", O_CREAT | O_APPEND | O_WRONLY | O_SYNC},
      {"sa", O_CREAT | O_APPEND | O_WRONLY | O_SYNC},
      {"as+", O_CREAT | O_APPEND | O_RDWR | O_SYNC},
      {"sa+", O_CREAT | O_APPEND | O_RDWR | O_SYNC},
  };
  for (size_t i = 0; i < sizeof choices / sizeof *choices; ++i) {
    if (codec_matches(input, choices[i].name)) {
      *flags = choices[i].flags;
      return true;
    }
  }
  node_fs_invalid_value("flags", "is invalid", input);
  return false;
}

static bool node_fs_mode(tsv input, const char *name, mode_t default_mode,
                         mode_t *mode) {
  if (nullish(input)) {
    *mode = default_mode;
    return true;
  }
  if (is_str(input)) {
    tsstr *text = as_str(input);
    double number = 0;
    bool valid = text->len != 0;
    for (uint32_t i = 0; valid && i < text->len; ++i) {
      uint16_t unit = text->units[i];
      valid = unit >= '0' && unit <= '7';
      number = number * 8 + unit - '0';
    }
    if (!valid) {
      node_fs_invalid_value(
          name, "must be a 32-bit unsigned integer or an octal string", input);
      return false;
    }
    input = from_d(number);
  }
  uint64_t numeric;
  if (!node_buffer_range_arg(input, name, UINT32_MAX, &numeric))
    return false;
  *mode = (mode_t)numeric;
  return true;
}

static int node_fs_open(const char *path, int flags, mode_t mode) {
  int fd;
  do {
    fd = open(path, flags | O_CLOEXEC, mode);
  } while (fd < 0 && errno == EINTR);
  if (fd < 0)
    node_fs_system_error(errno, "open", path, NULL);
  return fd;
}

NODE_FS_NATIVE(openSync) {
  int flags;
  mode_t mode;
  if (!node_fs_flags(array_argument(args, n, 1), &flags) ||
      !node_fs_mode(array_argument(args, n, 2), "mode", 0666, &mode))
    return TSV_EXCEPTION;
  char *path = node_fs_path(array_argument(args, n, 0), "path");
  if (!path)
    return TSV_EXCEPTION;
  int fd = node_fs_open(path, flags, mode);
  free(path);
  return fd < 0 ? TSV_EXCEPTION : from_d(fd);
}

NODE_FS_NATIVE(closeSync) {
  uint64_t fd;
  if (!node_buffer_range_arg(array_argument(args, n, 0), "fd", INT32_MAX, &fd))
    return TSV_EXCEPTION;
  return close((int)fd) < 0 ? node_fs_system_error(errno, "close", NULL, NULL)
                            : TSV_UNDEFINED;
}

NODE_FS_NATIVE(fsyncSync) {
  uint64_t fd;
  if (!node_buffer_range_arg(array_argument(args, n, 0), "fd", INT32_MAX, &fd))
    return TSV_EXCEPTION;
  int result;
  do {
    result = fsync((int)fd);
  } while (result < 0 && errno == EINTR);
  return result < 0 ? node_fs_system_error(errno, "fsync", NULL, NULL)
                    : TSV_UNDEFINED;
}

static bool node_fs_access_mode(tsv value, int *mode) {
  if (nullish(value)) {
    *mode = F_OK;
    return true;
  }
  double number = is_num(value) ? to_d(value) : NAN;
  if (!isfinite(number) || trunc(number) != number || number < INT32_MIN ||
      number > INT32_MAX) {
    node_error_ascii("TypeError", "ERR_INVALID_ARG_TYPE",
                     "mode must be int32 or null/undefined");
    return false;
  }
  if (number < 0 || number > 7) {
    node_error_ascii("RangeError", "ERR_OUT_OF_RANGE",
                     "mode is out of range: >= 0 && <= 7");
    return false;
  }
  *mode = (int)number;
  return true;
}

NODE_FS_NATIVE(accessSync) {
  char *path = node_fs_path(array_argument(args, n, 0), "path");
  if (!path)
    return TSV_EXCEPTION;
  int mode;
  tsv result = TSV_EXCEPTION;
  if (node_fs_access_mode(array_argument(args, n, 1), &mode))
    result = access(path, mode) < 0
                 ? node_fs_system_error(errno, "access", path, NULL)
                 : TSV_UNDEFINED;
  free(path);
  return result;
}

NODE_FS_NATIVE(existsSync) {
  char *path = node_fs_path(array_argument(args, n, 0), "path");
  if (!path) {
    tsllvm_rt_take_exception();
    return TSV_FALSE;
  }
  bool exists = access(path, F_OK) == 0;
  free(path);
  return from_bool(exists);
}

NODE_FS_NATIVE(unlinkSync) {
  char *path = node_fs_path(array_argument(args, n, 0), "path");
  if (!path)
    return TSV_EXCEPTION;
  tsv result = unlink(path) < 0
                   ? node_fs_system_error(errno, "unlink", path, NULL)
                   : TSV_UNDEFINED;
  free(path);
  return result;
}

NODE_FS_NATIVE(renameSync) {
  char *path = node_fs_path(array_argument(args, n, 0), "oldPath");
  if (!path)
    return TSV_EXCEPTION;
  char *dest = node_fs_path(array_argument(args, n, 1), "newPath");
  tsv result = TSV_EXCEPTION;
  if (dest)
    result = rename(path, dest) < 0
                 ? node_fs_system_error(errno, "rename", path, dest)
                 : TSV_UNDEFINED;
  free(dest);
  free(path);
  return result;
}

// clang-format off
#include "tsllvm_node_fs_files.c"
#include "tsllvm_node_fs_descriptors.c"
#include "tsllvm_node_fs_directories.c"
#include "tsllvm_node_fs_stat.c"
// clang-format on

#undef NODE_FS_NATIVE
