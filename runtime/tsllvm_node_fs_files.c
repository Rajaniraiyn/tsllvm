// Whole-file operations own a descriptor only when they opened it.
typedef struct {
  tsv encoding, flag, mode, flush, buffer;
} tsnode_file_options;

static bool node_fs_encoding_option(tsv input, const char *default_encoding,
                                    tsv *encoding) {
  if (nullish(input) || is_function(input)) {
    *encoding =
        default_encoding ? from_str(ascii(default_encoding)) : TSV_UNDEFINED;
    return true;
  }
  if (is_str(input)) {
    *encoding = input;
  } else if (is_object(input)) {
    *encoding = get_property(input, ascii("encoding"));
    if (*encoding == TSV_EXCEPTION)
      return false;
  } else {
    node_invalid_type(
        "The \"options\" argument must be one of type string or object", input);
    return false;
  }
  if (truthy(*encoding) && !codec_matches(*encoding, "buffer") &&
      !node_buffer_encoding(*encoding)) {
    node_fs_invalid_value("encoding", "is invalid encoding", *encoding);
    return false;
  }
  if (is_object(input)) {
    tsv signal = get_property(input, ascii("signal"));
    if (signal == TSV_EXCEPTION)
      return false;
    if (signal != TSV_UNDEFINED) {
      tsv aborted = is_object(signal) ? get_property(signal, ascii("aborted"))
                                      : TSV_UNDEFINED;
      if (aborted == TSV_EXCEPTION)
        return false;
      if (aborted == TSV_UNDEFINED) {
        node_invalid_type("The \"options.signal\" property must be an instance "
                          "of AbortSignal",
                          signal);
        return false;
      }
    }
  }
  return true;
}

static bool node_fs_file_options(tsv input, tsnode_file_options *options,
                                 const char *default_encoding,
                                 const char *default_flag) {
  *options = (tsnode_file_options){
      .flag = from_str(ascii(default_flag)),
      .mode = TSV_UNDEFINED,
      .flush = TSV_UNDEFINED,
      .buffer = TSV_UNDEFINED,
  };
  if (!node_fs_encoding_option(input, default_encoding, &options->encoding))
    return false;
  if (!is_object(input) || is_function(input))
    return true;
  options->flag = get_property(input, ascii("flag"));
  if (options->flag == TSV_EXCEPTION)
    return false;
  if (!default_encoding) {
    options->buffer = get_property(input, ascii("buffer"));
    return options->buffer != TSV_EXCEPTION;
  }
  options->flush = get_property(input, ascii("flush"));
  if (options->flush == TSV_EXCEPTION)
    return false;
  options->mode = get_property(input, ascii("mode"));
  return options->mode != TSV_EXCEPTION;
}

static bool node_fs_user_fd(tsv value, bool fast) {
  if (!is_num(value))
    return false;
  double raw = to_d(value);
  return raw >= (fast ? INT32_MIN : 0) && raw <= INT32_MAX && trunc(raw) == raw;
}

static bool node_fs_exact_utf8(tsv value) {
  return codec_matches(value, "utf8") || codec_matches(value, "utf-8");
}

static int node_fs_open_file(tsv input, tsv flag, mode_t mode, bool fast,
                             bool *close_file) {
  *close_file = !node_fs_user_fd(input, fast);
  if (!*close_file)
    return (int)to_d(input);
  char *path = node_fs_path(input, "path");
  if (!path)
    return -1;
  int flags;
  int fd = node_fs_flags(flag, &flags) ? node_fs_open(path, flags, mode) : -1;
  free(path);
  return fd;
}

static tsview *node_fs_byte_view(tsv input) {
  return binary_brand(input, TSV_HEAP_TYPED_ARRAY) ||
                 binary_brand(input, TSV_HEAP_DATA_VIEW)
             ? (tsview *)as_object(input)
             : NULL;
}

static ssize_t node_fs_read(int fd, uint8_t *data, size_t size) {
  ssize_t count;
  do {
    count = read(fd, data, size);
  } while (count < 0 && errno == EINTR);
  return count;
}

static tsv node_fs_close_file(int fd, bool owned, int error, const char *call) {
  if (owned && close(fd) < 0 && !error) {
    error = errno;
    call = "close";
  }
  return error ? node_fs_system_error(error, call, NULL, NULL) : TSV_UNDEFINED;
}

static tsv node_fs_read_result(tsv encoding, tsv buffer, uint64_t length) {
  tsview *view = node_uint8_view(buffer);
  tsv result = length == typed_array_length(view)
                   ? buffer
                   : node_buffer_view(view->buffer, view->offset, length);
  if (!truthy(encoding))
    return result;
  tsv method = get_property(result, key_tostring());
  if (method == TSV_EXCEPTION)
    return method;
  if (!is_function(method))
    return binary_type_error("buffer.toString is not a function");
  return call_js(method, result, &encoding, 1);
}

NODE_FS_NATIVE(readFileSync) {
  tsnode_file_options options;
  if (!node_fs_file_options(array_argument(args, n, 1), &options, NULL, "r"))
    return TSV_EXCEPTION;
  bool supplied = options.buffer != TSV_UNDEFINED;
  if (supplied && !node_fs_byte_view(options.buffer) &&
      !is_function(options.buffer))
    return node_invalid_type(
        "The \"options.buffer\" property must be an instance of Buffer, "
        "TypedArray, or DataView or of type function",
        options.buffer);
  bool fast = node_fs_exact_utf8(options.encoding) && !supplied;
  bool owned;
  int fd = node_fs_open_file(array_argument(args, n, 0), options.flag, 0666,
                             fast, &owned);
  if (fd < 0)
    return owned ? TSV_EXCEPTION
                 : node_fs_system_error(EBADF, "read", NULL, NULL);

  uint64_t expected = 0;
  if (!fast) {
    struct stat info;
    if (fstat(fd, &info) < 0)
      return node_fs_close_file(fd, owned, errno, "fstat");
    if (S_ISREG(info.st_mode))
      expected = info.st_size;
  }
  if (expected > INT32_MAX) {
    node_fs_close_file(fd, owned, 0, "close");
    char text[128];
    snprintf(text, sizeof text, "File size (%" PRIu64 ") is greater than 2 GiB",
             expected);
    return node_error_ascii("RangeError", "ERR_FS_FILE_TOO_LARGE", text);
  }

  tsv buffer = TSV_UNDEFINED;
  uint8_t *data = NULL;
  uint64_t capacity = expected, used = 0;
  if (supplied) {
    tsv value = options.buffer, size = from_d((double)expected);
    if (is_function(value))
      value = call_js(value, TSV_UNDEFINED, &size, 1);
    tsview *view = value != TSV_EXCEPTION ? node_fs_byte_view(value) : NULL;
    if (!view) {
      if (owned)
        close(fd);
      return value == TSV_EXCEPTION
                 ? value
                 : node_invalid_type(
                       "The return value of \"options.buffer\" must be an "
                       "instance of Buffer, TypedArray, or DataView",
                       value);
    }
    capacity = 0;
    view_byte_length(view, &capacity);
    if (capacity < expected) {
      if (owned)
        close(fd);
      char text[148];
      snprintf(text, sizeof text,
               "The property 'options.buffer.byteLength' is too small to "
               "contain the entire file. Received %" PRIu64,
               capacity);
      return node_error_ascii("TypeError", "ERR_INVALID_ARG_VALUE", text);
    }
    buffer =
        node_buffer_view(view->buffer, capacity ? view->offset : 0, capacity);
    data = capacity ? typed_array_address(view, 0) : NULL;
  } else if (!fast && expected) {
    buffer = node_buffer_allocated(expected, true);
    if (buffer == TSV_EXCEPTION) {
      if (owned)
        close(fd);
      return buffer;
    }
    data = typed_array_address(node_uint8_view(buffer), 0);
  }

  int error = 0;
  for (;;) {
    uint64_t limit = expected ? expected : capacity;
    if (used == limit) {
      if (expected)
        break;
      if (supplied) {
        uint8_t extra;
        ssize_t count = node_fs_read(fd, &extra, 1);
        if (count < 0)
          error = errno;
        else if (count > 0) {
          if (owned)
            close(fd);
          char text[148];
          snprintf(text, sizeof text,
                   "The property 'options.buffer.byteLength' is too small to "
                   "contain the entire file. Received %" PRIu64,
                   capacity);
          return node_error_ascii("TypeError", "ERR_INVALID_ARG_VALUE", text);
        }
        break;
      }
      if (capacity == INT32_MAX) {
        error = EFBIG;
        break;
      }
      capacity = capacity ? capacity * 2 : 8192;
      if (capacity > INT32_MAX)
        capacity = INT32_MAX;
      data = xrealloc(data, capacity);
      limit = capacity;
    }
    ssize_t count = node_fs_read(fd, data + used, limit - used);
    if (count <= 0) {
      if (count < 0)
        error = errno;
      break;
    }
    used += count;
  }
  tsv outcome = node_fs_close_file(fd, owned, error, "read");
  if (buffer == TSV_UNDEFINED) {
    if (outcome != TSV_EXCEPTION) {
      if (fast) {
        outcome = node_buffer_decode(data, used, NODE_ENCODING_UTF8);
      } else {
        tsv fresh = node_buffer_allocated(used, true);
        outcome = fresh;
        if (fresh != TSV_EXCEPTION) {
          if (used)
            memcpy(typed_array_address(node_uint8_view(fresh), 0), data, used);
          outcome = node_fs_read_result(options.encoding, fresh, used);
        }
      }
    }
    free(data);
    return outcome;
  }
  return outcome == TSV_EXCEPTION
             ? outcome
             : node_fs_read_result(options.encoding, buffer, used);
}

static tsv node_fs_write_file(const tsv *args, uint64_t count, bool append) {
  tsv path = array_argument(args, count, 0);
  tsv data_arg = array_argument(args, count, 1);
  tsnode_file_options options;
  if (!node_fs_file_options(array_argument(args, count, 2), &options, "utf8",
                            append ? "a" : "w"))
    return TSV_EXCEPTION;
  if (!nullish(options.flush) && options.flush != TSV_FALSE &&
      options.flush != TSV_TRUE)
    return node_invalid_type(
        "The \"options.flush\" property must be of type boolean",
        options.flush);
  mode_t mode;
  if (!node_fs_mode(options.mode, "mode", 0666, &mode))
    return TSV_EXCEPTION;
  if (!truthy(options.flag) || (append && node_fs_user_fd(path, false)))
    options.flag = from_str(ascii(append ? "a" : "w"));

  bool fast = is_str(data_arg) && node_fs_exact_utf8(options.encoding);
  uint8_t *temporary = NULL;
  const uint8_t *data = NULL;
  uint64_t length = 0;
  if (is_str(data_arg)) {
    tsstr *text = as_str(data_arg);
    tsnode_encoding encoding = node_buffer_encoding(options.encoding);
    if (!encoding)
      encoding = NODE_ENCODING_UTF8;
    if (codec_matches(options.encoding, "buffer"))
      return node_unknown_encoding(options.encoding);
    uint64_t estimate = node_buffer_encoded_size(text, encoding);
    temporary = xrealloc(NULL, estimate ? estimate : 1);
    length = node_buffer_encode(temporary, text, encoding);
    data = temporary;
  } else if (node_fs_byte_view(data_arg)) {
    tsview *view = node_fs_byte_view(data_arg);
    view_byte_length(view, &length);
    if (length)
      data = typed_array_address(view, 0);
  } else {
    return node_invalid_type("The \"data\" argument must be of type string or "
                             "an instance of Buffer, TypedArray, or DataView",
                             data_arg);
  }

  bool owned;
  int fd = node_fs_open_file(path, options.flag, mode, fast, &owned);
  if (fd < 0) {
    free(temporary);
    return owned ? TSV_EXCEPTION
                 : node_fs_system_error(EBADF, "write", NULL, NULL);
  }
  int error = 0;
  const char *call = "write";
  while (length) {
    ssize_t written = write(fd, data, length);
    if (written < 0) {
      if (errno == EINTR)
        continue;
      error = errno;
      break;
    }
    if (!written) {
      error = EIO;
      break;
    }
    data += written;
    length -= written;
  }
  free(temporary);
  if (!error && !fast && options.flush == TSV_TRUE) {
    call = "fsync";
    int status;
    do {
      status = fsync(fd);
    } while (status < 0 && errno == EINTR);
    if (status < 0)
      error = errno;
  }
  return node_fs_close_file(fd, owned, error, call);
}

NODE_FS_NATIVE(writeFileSync) { return node_fs_write_file(args, n, false); }
NODE_FS_NATIVE(appendFileSync) { return node_fs_write_file(args, n, true); }
