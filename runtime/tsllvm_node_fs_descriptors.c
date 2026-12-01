// Descriptor operations transfer bytes without copying the caller's view.
typedef struct {
  tsv offset, length, position;
} tsnode_io;

static tsv node_fs_view_bytes(tsv view) {
  return get_property(view, ascii("byteLength"));
}

static tsv node_fs_remaining_bytes(tsv view, tsv offset) {
  tsv size = node_fs_view_bytes(view);
  return size == TSV_EXCEPTION ? size : tsllvm_rt_binary_sub(size, offset);
}

static bool node_fs_io_options(tsnode_io *io, tsv options, tsv buffer) {
  io->offset =
      nullish(options) ? TSV_UNDEFINED : get_property(options, ascii("offset"));
  if (io->offset == TSV_EXCEPTION)
    return false;
  if (io->offset == TSV_UNDEFINED)
    io->offset = from_d(0);
  io->length =
      nullish(options) ? TSV_UNDEFINED : get_property(options, ascii("length"));
  if (io->length == TSV_UNDEFINED)
    io->length = node_fs_remaining_bytes(buffer, io->offset);
  if (io->length == TSV_EXCEPTION)
    return false;
  io->position =
      nullish(options) ? TSV_NULL : get_property(options, ascii("position"));
  return io->position != TSV_EXCEPTION;
}

static bool node_fs_read_position(tsv input, int32_t length,
                                  int64_t *position) {
  *position = -1;
  if (nullish(input))
    return true;
  if (is_num(input)) {
    double value = to_d(input);
    if (!isfinite(value) || trunc(value) != value)
      node_out_of_range("position", "an integer", input);
    else if (value < -1 || value > MAX_SAFE_LENGTH)
      node_out_of_range("position", ">= -1 && <= 9007199254740991", input);
    else {
      *position = (int64_t)value;
      return true;
    }
    return false;
  }
  if (!is_bigint(input)) {
    node_invalid_type(
        "The \"position\" argument must be of type bigint or integer", input);
    return false;
  }
  uint32_t digits[2];
  bigview value = bigint_view(input, digits);
  uint64_t maximum = (uint64_t)INT64_MAX - (int64_t)length;
  uint64_t magnitude = value.count <= 2 && value.count ? value.digits[0] : 0;
  if (value.count == 2)
    magnitude |= (uint64_t)value.digits[1] << 32;
  if (value.count <= 2 &&
      (value.negative ? magnitude <= 1 : magnitude <= maximum)) {
    // A negative length is diagnosed before the syscall.
    if (!value.negative && magnitude <= INT64_MAX)
      *position = (int64_t)magnitude;
    return true;
  }
  char range[64];
  snprintf(range, sizeof range, ">= -1 && <= %" PRIu64, maximum);
  node_out_of_range("position", range, input);
  return false;
}

static int64_t node_fs_write_position(tsv input) {
  if (!is_num(input))
    return -1;
  double value = to_d(input);
  return isfinite(value) && trunc(value) == value && value >= 0 &&
                 value <= MAX_SAFE_LENGTH
             ? (int64_t)value
             : -1;
}

static tsv node_fs_io_bound(const char *name, double maximum, tsv input) {
  char number[40], range[48];
  int used = num_format(maximum, number);
  snprintf(range, sizeof range, "<= %.*s", used, number);
  return node_out_of_range(name, range, input);
}

static bool node_fs_io_view_limit(tsview *view, uint64_t offset,
                                  uint64_t length) {
  uint64_t size = 0;
  view_byte_length(view, &size);
  if (offset > size) {
    node_fs_io_bound("offset", (double)size, from_d((double)offset));
    return false;
  }
  if (length > size - offset) {
    node_fs_io_bound("length", (double)(size - offset), from_d((double)length));
    return false;
  }
  return true;
}

static tsv node_fs_transfer(int fd, uint8_t *bytes, size_t length,
                            int64_t position, bool writing) {
  size_t total = 0;
  do {
    ssize_t count;
    do {
      if (writing)
        count = position < 0 ? write(fd, bytes + total, length - total)
                             : pwrite(fd, bytes + total, length - total,
                                      position + (int64_t)total);
      else
        count = position < 0 ? read(fd, bytes, length)
                             : pread(fd, bytes, length, position);
    } while (count < 0 && errno == EINTR);
    if (count < 0 && !total)
      return node_fs_system_error(errno, writing ? "write" : "read", NULL,
                                  NULL);
    if (count <= 0)
      break;
    total += (size_t)count;
  } while (writing && total < length);
  return from_d((double)total);
}

NODE_FS_NATIVE(readSync) {
  tsv buffer = array_argument(args, n, 1);
  tsview *view = node_fs_byte_view(buffer);
  if (!view)
    return node_invalid_type("The \"buffer\" argument must be an instance of "
                             "Buffer, TypedArray, or DataView",
                             buffer);

  tsnode_io io = {array_argument(args, n, 2), array_argument(args, n, 3),
                  array_argument(args, n, 4)};
  if (n <= 3 || io.offset == TSV_NULL ||
      (is_object(io.offset) && !is_function(io.offset))) {
    if (!nullish(io.offset)) {
      tsv array = is_array_exotic(io.offset, "IsArray");
      if (array == TSV_EXCEPTION)
        return array;
      if (array == TSV_TRUE || !is_object(io.offset) || is_function(io.offset))
        return node_invalid_type(
            "The \"options\" argument must be of type object", io.offset);
    }
    if (!node_fs_io_options(&io, io.offset, buffer))
      return TSV_EXCEPTION;
  }

  uint64_t offset = 0;
  if (io.offset != TSV_UNDEFINED &&
      !node_buffer_range_arg(io.offset, "offset", MAX_SAFE_LENGTH, &offset))
    return TSV_EXCEPTION;
  tsv amount = tsllvm_rt_binary_bitor(io.length, from_d(0));
  if (amount == TSV_EXCEPTION)
    return amount;
  int32_t length = (int32_t)to_d(amount);
  int64_t position;
  if (!node_fs_read_position(io.position, length, &position))
    return TSV_EXCEPTION;
  if (!length)
    return from_d(0);

  tsv empty_check = node_fs_view_bytes(buffer);
  if (empty_check == TSV_EXCEPTION)
    return empty_check;
  if (is_num(empty_check) && to_d(empty_check) == 0) {
    if (view->object.properties.prototype == node_buffer_proto)
      return node_error_ascii("TypeError", "ERR_INVALID_ARG_VALUE",
                              "The argument 'buffer' is empty and cannot be "
                              "written. Received <Buffer >");
    return node_fs_invalid_value("buffer", "is empty and cannot be written",
                                 buffer);
  }
  tsv size = node_fs_view_bytes(buffer);
  double limit;
  if (!numeric_value(size, &limit))
    return TSV_EXCEPTION;
  if (length < 0)
    return node_out_of_range("length", ">= 0", amount);
  if ((double)offset + length > limit)
    return node_fs_io_bound("length", limit - offset, amount);
  uint64_t fd;
  if (!node_buffer_range_arg(array_argument(args, n, 0), "fd", INT32_MAX,
                             &fd) ||
      !node_fs_io_view_limit(view, offset, (size_t)length))
    return TSV_EXCEPTION;
  return node_fs_transfer((int)fd, typed_array_address(view, 0) + offset,
                          (size_t)length, position, false);
}

static tsv node_fs_write_view(tsv fd_arg, tsv buffer, tsview *view,
                              tsnode_io io) {
  if ((io.offset == TSV_NULL ||
       (is_object(io.offset) && !is_function(io.offset))) &&
      !node_fs_io_options(&io, io.offset, buffer))
    return TSV_EXCEPTION;
  uint64_t offset = 0;
  if (!nullish(io.offset) &&
      !node_buffer_range_arg(io.offset, "offset", MAX_SAFE_LENGTH, &offset))
    return TSV_EXCEPTION;
  if (!is_num(io.length))
    io.length = node_fs_remaining_bytes(buffer, from_d((double)offset));
  if (io.length == TSV_EXCEPTION)
    return io.length;
  tsv size = node_fs_view_bytes(buffer);
  double limit;
  if (!numeric_value(size, &limit))
    return TSV_EXCEPTION;
  if ((double)offset > limit)
    return node_fs_io_bound("offset", limit, from_d((double)offset));
  if (to_d(io.length) > limit - offset)
    return node_fs_io_bound("length", limit - offset, io.length);
  if (to_d(io.length) < 0)
    return node_out_of_range("length", ">= 0", io.length);
  uint64_t length, fd;
  if (!node_buffer_range_arg(io.length, "length", INT32_MAX, &length) ||
      !node_buffer_range_arg(fd_arg, "fd", INT32_MAX, &fd) ||
      !node_fs_io_view_limit(view, offset, length))
    return TSV_EXCEPTION;
  uint8_t empty;
  uint8_t *bytes = length ? typed_array_address(view, 0) + offset : &empty;
  return node_fs_transfer((int)fd, bytes, length,
                          node_fs_write_position(io.position), true);
}

NODE_FS_NATIVE(writeSync) {
  tsv fd_arg = array_argument(args, n, 0);
  tsv data = array_argument(args, n, 1);
  tsnode_io io = {array_argument(args, n, 2), array_argument(args, n, 3),
                  array_argument(args, n, 4)};
  tsview *view = node_fs_byte_view(data);
  if (view)
    return node_fs_write_view(fd_arg, data, view, io);
  if (!is_str(data))
    return node_invalid_type(
        "The \"buffer\" argument must be of type string or an instance of "
        "Buffer, TypedArray, or DataView",
        data);
  tsstr *text = as_str(data);
  tsnode_encoding encoding = node_buffer_encoding(io.length);
  if (encoding == NODE_ENCODING_HEX && (text->len & 1)) {
    char reason[80];
    snprintf(reason, sizeof reason, "is invalid for data of length %u",
             text->len);
    return node_fs_invalid_value("encoding", reason, io.length);
  }
  uint64_t fd;
  if (!node_buffer_range_arg(fd_arg, "fd", INT32_MAX, &fd))
    return TSV_EXCEPTION;
  if (encoding == NODE_ENCODING_UNKNOWN)
    encoding = NODE_ENCODING_UTF8;
  uint64_t capacity = node_buffer_encoded_size(text, encoding);
  uint8_t *bytes = xrealloc(NULL, capacity ? capacity : 1);
  size_t length = node_buffer_encode(bytes, text, encoding);
  tsv result = node_fs_transfer((int)fd, bytes, length,
                                node_fs_write_position(io.offset), true);
  free(bytes);
  return result;
}
