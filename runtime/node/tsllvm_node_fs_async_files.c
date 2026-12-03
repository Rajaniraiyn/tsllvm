// Whole-file requests use a single worker admission for small regular files.
// Larger transfers return to the owner between bounded blocking reads/writes.
enum { NODE_FS_CHUNK = 512 * 1024 };

typedef enum {
  FS_FILE_OPEN,
  FS_FILE_TRANSFER,
  FS_FILE_CLOSE,
  FS_FILE_DONE,
} tsfs_file_phase;

enum {
  FS_FILE_PROMISE,
  FS_FILE_ENCODING,
  FS_FILE_SIGNAL,
  FS_FILE_SUPPLIED,
  FS_FILE_DESTINATION,
  FS_FILE_REASON,
  FS_FILE_ROOT_COUNT,
};

typedef struct {
  tsworker_request worker;
  tshost_watch read_watch;
  tsv roots[FS_FILE_ROOT_COUNT];
  char *path;
  uint8_t *bytes;
  uint64_t used, capacity, expected;
  tsfs_file_phase phase;
  int fd, flags, error, pipe_blocking_flags;
  mode_t mode;
  const char *call;
  bool write, flush, defer_read, poll_pipe, pipe_ready;
} tsfs_file;

static void worker_file_error(tsfs_file *file, const char *call, int error) {
  file->error = error;
  file->call = call;
  file->phase = file->fd < 0 ? FS_FILE_DONE : FS_FILE_CLOSE;
}

static void worker_file_close(tsfs_file *file) {
  if (file->flush && !file->error) {
    int status;
    do {
      status = fsync(file->fd);
    } while (status < 0 && errno == EINTR);
    if (status < 0) {
      file->error = errno;
      file->call = "fsync";
    }
  }
  if (close(file->fd) < 0 && !file->error) {
    file->error = errno;
    file->call = "close";
  }
  file->fd = -1;
  file->phase = FS_FILE_DONE;
}

static bool worker_file_reserve(tsfs_file *file, uint64_t next) {
  if (next > INT32_MAX) {
    worker_file_error(file, "read", EFBIG);
    return false;
  }
  uint8_t *bytes = realloc(file->bytes, next);
  if (!bytes) {
    worker_file_error(file, "read", ENOMEM);
    return false;
  }
  file->bytes = bytes;
  file->capacity = next;
  return true;
}

static void fs_file_read(tsfs_file *file, bool nonblocking) {
  if (file->used == file->capacity) {
    if (file->expected && file->used == file->expected) {
      file->phase = FS_FILE_CLOSE;
      return;
    }
    uint64_t next =
        file->expected ? file->expected : file->used + NODE_FS_CHUNK;
    if (!worker_file_reserve(file, next))
      return;
  }
  uint64_t count = file->capacity - file->used;
  if (count > NODE_FS_CHUNK)
    count = NODE_FS_CHUNK;
  ssize_t got = node_fs_read(file->fd, file->bytes + file->used, count);
  if (got < 0) {
    if (nonblocking && (errno == EAGAIN || errno == EWOULDBLOCK))
      return;
    worker_file_error(file, "read", errno);
    return;
  }
  file->used += got;
  if (!got || (file->expected && file->used == file->expected))
    file->phase = FS_FILE_CLOSE;
}

static void worker_file_write(tsfs_file *file) {
  uint64_t count = file->expected - file->used;
  if (!count) {
    file->phase = FS_FILE_CLOSE;
    return;
  }
  if (count > NODE_FS_CHUNK)
    count = NODE_FS_CHUNK;
  ssize_t wrote;
  do {
    wrote = write(file->fd, file->bytes + file->used, count);
  } while (wrote < 0 && errno == EINTR);
  if (wrote <= 0) {
    worker_file_error(file, "write", wrote < 0 ? errno : EIO);
    return;
  }
  file->used += wrote;
  if (file->used == file->expected)
    file->phase = FS_FILE_CLOSE;
}

static void worker_file_transfer(tsfs_file *file) {
  if (file->write)
    worker_file_write(file);
  else
    fs_file_read(file, false);
}

static void execute_fs_file(tsworker_request *operation) {
  tsfs_file *file = (tsfs_file *)operation;
  if (file->phase == FS_FILE_CLOSE) {
    worker_file_close(file);
    return;
  }
  if (file->phase == FS_FILE_TRANSFER) {
    worker_file_transfer(file);
    return;
  }
  do {
    file->fd = open(file->path, file->flags | O_CLOEXEC, file->mode);
  } while (file->fd < 0 && errno == EINTR);
  if (file->fd < 0) {
    worker_file_error(file, "open", errno);
    return;
  }
  bool short_file =
      file->write && !file->flush && file->expected <= NODE_FS_CHUNK;
  if (!file->write) {
    struct stat info;
    if (fstat(file->fd, &info) < 0) {
      worker_file_error(file, "fstat", errno);
      return;
    }
    if (S_ISREG(info.st_mode)) {
      file->expected = info.st_size;
      short_file = !file->defer_read && file->expected > 0 &&
                   file->expected <= NODE_FS_CHUNK;
    }
    file->poll_pipe = file->poll_pipe && S_ISFIFO(info.st_mode);
  }
  file->phase = FS_FILE_TRANSFER;
  if (short_file) {
    while (file->phase == FS_FILE_TRANSFER)
      worker_file_transfer(file);
    worker_file_close(file);
  }
}

static tsv node_fs_check_abort(tsv signal) {
  if (signal == TSV_UNDEFINED)
    return TSV_UNDEFINED;
  tsv aborted = tsllvm_rt_object_get(signal, from_str(ascii("aborted")), NULL);
  if (aborted == TSV_EXCEPTION || !truthy(aborted))
    return aborted == TSV_EXCEPTION ? aborted : TSV_UNDEFINED;
  tsv cause = tsllvm_rt_object_get(signal, from_str(ascii("reason")), NULL);
  if (cause == TSV_EXCEPTION)
    return cause;
  node_error_ascii(ERROR, "ABORT_ERR", "The operation was aborted");
  tsv reason = tsllvm_rt_take_exception();
  define(as_object(reason), key_name(), from_str(ascii("AbortError")),
         DATA_PROPERTY);
  define(as_object(reason), ascii("cause"), cause, WRITABLE | CONFIGURABLE);
  tsllvm_rt_raise(reason);
  return TSV_EXCEPTION;
}

static tsv node_fs_buffer_too_small(uint64_t length) {
  char message[148];
  snprintf(message, sizeof message,
           "The property 'options.buffer.byteLength' is too small to contain "
           "the entire file. Received %" PRIu64,
           length);
  return node_error_ascii(TYPE_ERROR, "ERR_INVALID_ARG_VALUE", message);
}

static bool node_fs_prepare_destination(tsfs_file *file) {
  tsv destination = file->roots[FS_FILE_SUPPLIED];
  if (is_function(destination)) {
    tsv size = from_d((double)file->expected);
    destination = call_js(destination, TSV_UNDEFINED, &size, 1);
  }
  if (destination == TSV_EXCEPTION)
    return false;
  tsview *view = node_fs_byte_view(destination);
  if (!view) {
    node_invalid_type("The return value of \"options.buffer\" must be an "
                      "instance of Buffer, TypedArray, or DataView",
                      destination);
    return false;
  }
  uint64_t length = 0;
  view_byte_length(view, &length);
  if (length < file->expected) {
    node_fs_buffer_too_small(length);
    return false;
  }
  file->roots[FS_FILE_DESTINATION] = destination;
  return true;
}

static tsv node_fs_complete_read(tsfs_file *file) {
  tsv result;
  if (file->roots[FS_FILE_DESTINATION] != TSV_UNDEFINED) {
    tsview *target = node_fs_byte_view(file->roots[FS_FILE_DESTINATION]);
    uint64_t length = 0;
    if (!view_byte_length(target, &length) || length < file->used)
      return node_fs_buffer_too_small(length);
    if (file->used)
      memcpy(typed_array_address(target, 0), file->bytes, file->used);
    result = node_buffer_view(target->buffer, target->offset, file->used);
  } else {
    if (!file->used) {
      result = node_buffer_allocated(0, false);
      if (result == TSV_EXCEPTION)
        return result;
    } else {
      result = node_buffer_view(
          binary_wrap_buffer(array_buffer_proto, file->bytes, file->capacity,
                             file->capacity, false, false, false),
          0, file->used);
      file->bytes = NULL;
    }
  }
  return node_fs_read_result(file->roots[FS_FILE_ENCODING], result, file->used);
}

static void finish_fs_file(tsfs_file *file) {
  if (file->error) {
    node_errno_exception(file->error, file->call,
                         strcmp(file->call, "open") == 0 ? file->path : NULL,
                         NULL);
    tsv reason = tsllvm_rt_take_exception();
    settle(as_promise(file->roots[FS_FILE_PROMISE]), true, reason);
  } else if (file->roots[FS_FILE_REASON] != TSV_HOLE) {
    settle(as_promise(file->roots[FS_FILE_PROMISE]), true,
           file->roots[FS_FILE_REASON]);
  } else {
    tsv result = file->write ? TSV_UNDEFINED : node_fs_complete_read(file);
    if (result == TSV_EXCEPTION)
      settle(as_promise(file->roots[FS_FILE_PROMISE]), true,
             tsllvm_rt_take_exception());
    else
      resolve_promise(as_promise(file->roots[FS_FILE_PROMISE]), result);
  }
  free(file->bytes);
  free(file->path);
  free(file);
}

static bool watch_fs_pipe(tsfs_file *file) {
  if (!file->pipe_ready) {
    int flags = fcntl(file->fd, F_GETFL);
    if (flags < 0 || fcntl(file->fd, F_SETFL, flags | O_NONBLOCK) < 0) {
      file->poll_pipe = false;
      return false;
    }
    file->pipe_blocking_flags = flags;
  }
  if (host_watch_fd(&file->read_watch, file->fd, false, &file->worker.host,
                    file->roots, FS_FILE_ROOT_COUNT)) {
    file->pipe_ready = true;
    return true;
  }
  // A provider registration failure leaves the read unissued. Restore the
  // descriptor flags before handing it back to the blocking pool.
  file->poll_pipe = false;
  if (fcntl(file->fd, F_SETFL, file->pipe_blocking_flags) < 0)
    worker_file_error(file, "read", errno);
  return false;
}

static void fs_file_observe_abort(tsfs_file *file) {
  if (file->roots[FS_FILE_REASON] == TSV_HOLE && !file->error &&
      node_fs_check_abort(file->roots[FS_FILE_SIGNAL]) == TSV_EXCEPTION) {
    file->roots[FS_FILE_REASON] = tsllvm_rt_take_exception();
    file->flush = false;
    if (file->fd >= 0)
      file->phase = FS_FILE_CLOSE;
  }
}

static void complete_fs_file(tsjob *job) {
  tsfs_file *file = (tsfs_file *)job;
  fs_file_observe_abort(file);
  if (file->phase == FS_FILE_TRANSFER && file->defer_read) {
    file->defer_read = false;
    if (!node_fs_prepare_destination(file)) {
      file->roots[FS_FILE_REASON] = tsllvm_rt_take_exception();
      file->phase = FS_FILE_CLOSE;
    } else {
      // The buffer callback can abort synchronously. The open request has
      // retired, so the only further submission on abort is the close.
      fs_file_observe_abort(file);
    }
  }
  if (file->phase == FS_FILE_TRANSFER && file->poll_pipe) {
    if (file->pipe_ready)
      fs_file_read(file, true);
    if (file->phase == FS_FILE_TRANSFER && watch_fs_pipe(file))
      return;
  }
  if (file->phase != FS_FILE_DONE) {
    int error = host_submit(&file->worker, file->roots, FS_FILE_ROOT_COUNT);
    if (!error)
      return;
    worker_file_error(file, "open", error);
    if (file->fd >= 0)
      worker_file_close(file);
  }
  finish_fs_file(file);
}

static tsv submit_fs_file(const tsv *args, uint64_t count, bool write,
                          bool append) {
  activate_dynamic_dispatcher();
  init_promise();
  tspromise *promise = new_promise(promise_prototype);
  tsfs_file *file = xrealloc(NULL, sizeof *file);
  *file = (tsfs_file){.worker = {.host.completion.run = complete_fs_file,
                                 .execute = execute_fs_file},
                      .fd = -1,
                      .mode = 0666,
                      .write = write,
                      .roots = {[FS_FILE_PROMISE] = boxed_object(promise),
                                [FS_FILE_SIGNAL] = TSV_UNDEFINED,
                                [FS_FILE_DESTINATION] = TSV_UNDEFINED,
                                [FS_FILE_REASON] = TSV_HOLE}};
  tsv options_arg = array_argument(args, count, write ? 2 : 1);
  tsnode_file_options options;
  if (!node_fs_file_options(options_arg, &options, write ? "utf8" : NULL,
                            write ? (append ? "a" : "w") : "r"))
    goto reject;
  file->roots[FS_FILE_ENCODING] = options.encoding;
  file->roots[FS_FILE_SUPPLIED] = options.buffer;
  file->defer_read = options.buffer != TSV_UNDEFINED;
  if (write) {
    if (!nullish(options.flush) &&
        !node_fs_boolean(options.flush, "options.flush"))
      goto reject;
    file->flush = options.flush == TSV_TRUE;
    tsnode_fs_write_data data;
    if (!node_fs_mode(options.mode, "mode", 0666, &file->mode) ||
        !node_fs_prepare_write_data(array_argument(args, count, 1),
                                    options.encoding, &data))
      goto reject;
    file->expected = data.length;
    file->bytes = data.allocation;
    if (!file->bytes && data.length) {
      file->bytes = xrealloc(NULL, data.length);
      memcpy(file->bytes, data.bytes, data.length);
    }
  } else if (file->defer_read &&
             !node_fs_byte_view(file->roots[FS_FILE_SUPPLIED]) &&
             !is_function(file->roots[FS_FILE_SUPPLIED])) {
    node_invalid_type("The \"options.buffer\" property must be an instance of "
                      "Buffer, TypedArray, or DataView or of type function",
                      file->roots[FS_FILE_SUPPLIED]);
    goto reject;
  }
  if (is_object(options_arg) && !is_function(options_arg)) {
    file->roots[FS_FILE_SIGNAL] = get_property(options_arg, ascii("signal"));
    if (file->roots[FS_FILE_SIGNAL] == TSV_EXCEPTION ||
        node_fs_check_abort(file->roots[FS_FILE_SIGNAL]) == TSV_EXCEPTION)
      goto reject;
  }
  if (!truthy(options.flag))
    options.flag = from_str(ascii(write ? (append ? "a" : "w") : "r"));
  file->path = node_fs_path(array_argument(args, count, 0), "path");
  if (!file->path || !node_fs_flags(options.flag, &file->flags))
    goto reject;
  file->poll_pipe = !write && !file->defer_read &&
                    file->roots[FS_FILE_SIGNAL] == TSV_UNDEFINED &&
                    !(file->flags & O_NONBLOCK);
  int error = host_submit(&file->worker, file->roots, FS_FILE_ROOT_COUNT);
  if (!error)
    return boxed_object(promise);
  node_errno_exception(error, "open", file->path, NULL);

reject:
  settle(promise, true, tsllvm_rt_take_exception());
  free(file->path);
  free(file->bytes);
  free(file);
  return boxed_object(promise);
}

NODE_FS_PROMISE(readFile) { return submit_fs_file(args, n, false, false); }
NODE_FS_PROMISE(writeFile) { return submit_fs_file(args, n, true, false); }
NODE_FS_PROMISE(appendFile) { return submit_fs_file(args, n, true, true); }
