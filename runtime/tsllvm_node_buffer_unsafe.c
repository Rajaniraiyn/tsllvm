static tsv node_buffer_unsafe(const tsv *args, uint64_t n, bool pooled) {
  tsv size_arg = array_argument(args, n, 0);
  double size;
  if (!node_buffer_size(size_arg, &size))
    return TSV_EXCEPTION;
  tsv alignment_arg = array_argument(args, n, 1);
  uint64_t alignment = 0;
  if (alignment_arg != TSV_UNDEFINED) {
    double number;
    if (!node_validate_integer(alignment_arg, "alignment", 1, 1 << 30, &number))
      return TSV_EXCEPTION;
    alignment = (uint64_t)number;
    if (alignment & (alignment - 1)) {
      char message[90];
      snprintf(message, sizeof message,
               "The argument 'alignment' must be a power of two. Received "
               "%" PRIu64,
               alignment);
      return node_error_ascii("TypeError", "ERR_INVALID_ARG_VALUE", message);
    }
    uint64_t maximum = MAX_SAFE_LENGTH - (alignment < 8 ? 8 : alignment);
    if (size > maximum) {
      char range[32];
      snprintf(range, sizeof range, "<= %" PRIu64, maximum);
      return node_out_of_range("size", range, size_arg);
    }
  }
  return node_buffer_allocate(size, pooled, alignment);
}

NODE_BUFFER_NATIVE(node_buffer_alloc_unsafe) {
  return node_buffer_unsafe(args, n, true);
}

NODE_BUFFER_NATIVE(node_buffer_alloc_unsafe_slow) {
  return node_buffer_unsafe(args, n, false);
}
