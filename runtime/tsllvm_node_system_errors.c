// Project native errno into Node's flat and structured error values.
typedef struct {
  const char *name;
  const char *description;
} tsnode_errno;

static tsnode_errno node_system_errno(int error) {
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

typedef struct {
  tsv number, code, syscall;
} tsnode_system_fields;

static tsnode_system_fields node_system_fields(int error, tsnode_errno detail,
                                               const char *syscall) {
  return (tsnode_system_fields){from_d(-error), from_str(ascii(detail.name)),
                                from_str(ascii(syscall))};
}

static void node_define_system_fields(tsobject *object,
                                      tsnode_system_fields fields,
                                      const char *description) {
  define(object, ascii("errno"), fields.number, DATA_PROPERTY);
  define(object, ascii("code"), fields.code, DATA_PROPERTY);
  if (description)
    define(object, key_message(), from_str(ascii(description)), DATA_PROPERTY);
  define(object, ascii("syscall"), fields.syscall, DATA_PROPERTY);
}

static tsv node_make_system_error(console_line *message) {
  error_constructor(ERROR);
  tsstr *text = str_alloc((uint32_t)message->len);
  memcpy(text->units, message->units, message->len * sizeof *text->units);
  dispose_line(message);
  return make_error(ERROR, from_str(text), TSV_UNDEFINED);
}

static RT_COLD tsv node_errno_exception(int error, const char *call,
                                        const char *path, const char *dest) {
  tsnode_errno detail = node_system_errno(error);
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
  tsv result = node_make_system_error(&message);
  tsobject *object = as_object(result);
  node_define_system_fields(object, node_system_fields(error, detail, call),
                            NULL);
  if (source)
    define(object, ascii("path"), from_str(source), DATA_PROPERTY);
  if (target)
    define(object, ascii("dest"), from_str(target), DATA_PROPERTY);
  tsllvm_rt_raise(result);
  return TSV_EXCEPTION;
}

static RT_COLD tsv node_system_error(int error_number, const char *operation) {
  tsnode_errno detail = node_system_errno(error_number);
  tsnode_system_fields fields =
      node_system_fields(error_number, detail, operation);
  tsv info = tsllvm_rt_object_new();
  node_define_system_fields(as_object(info), fields, detail.description);

  CONSOLE_LINE(message);
  put_cstr(&message, "A system error occurred: ");
  put_cstr(&message, operation);
  put_cstr(&message, " returned ");
  put_cstr(&message, detail.name);
  put_cstr(&message, " (");
  put_cstr(&message, detail.description);
  put_unit(&message, ')');
  tsv error = node_make_system_error(&message);
  tsobject *object = as_object(error);
  define(object, ascii("code"), from_str(ascii("ERR_SYSTEM_ERROR")),
         DATA_PROPERTY);
  define(object, key_name(), from_str(ascii("SystemError")),
         WRITABLE | CONFIGURABLE);
  define(object, ascii("info"), info, DATA_PROPERTY);
  define(object, ascii("errno"), fields.number, DATA_PROPERTY);
  define(object, ascii("syscall"), fields.syscall, DATA_PROPERTY);
  tsllvm_rt_raise(error);
  return TSV_EXCEPTION;
}
