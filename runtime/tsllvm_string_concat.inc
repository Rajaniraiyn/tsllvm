// V8's String::kMaxLength on 64-bit targets.
#define STRING_LENGTH_LIMIT ((1u << 29) - 24)

typedef struct {
  uint16_t *units;
  size_t length, capacity;
} tsstr_builder;

static inline bool str_builder_append(tsstr_builder *out, const uint16_t *units,
                                      size_t count, size_t initial_capacity) {
  if (!count)
    return true;
  if (out->length >= STRING_LENGTH_LIMIT ||
      count > STRING_LENGTH_LIMIT - out->length)
    return false;
  size_t length = out->length + count;
  if (length > out->capacity) {
    size_t capacity = out->capacity ? out->capacity * 2 : initial_capacity;
    capacity = capacity < length ? length : capacity;
    out->capacity =
        capacity > STRING_LENGTH_LIMIT ? STRING_LENGTH_LIMIT : capacity;
    out->units = xrealloc(out->units, out->capacity * sizeof *out->units);
  }
  memcpy(out->units + out->length, units, count * sizeof *out->units);
  out->length = length;
  return true;
}

struct tsstr_buffer {
  uint32_t used;
  uint32_t capacity;
  uint16_t units[];
};

static bool string_buffer_enabled(void) {
#ifdef TSLLVM_CONSOLE_COMPILER
  return false;
#else
  static _Thread_local int enabled;
  if (!enabled)
    enabled = getenv("TSLLVM_DISABLE_STRING_BUFFER") ? -1 : 1;
  return enabled > 0;
#endif
}

static tsstr *str_append(tsstr *left, tsstr *right, uint32_t length) {
  tsstr_buffer *buffer = left->buffer;
  // Every published string keeps its own length. Only extend the unused
  // tail. Appending to a saved prefix must fork the buffer.
  if (!buffer || left->len != buffer->used || length > buffer->capacity) {
    uint32_t capacity = left->len * 2;
    if (capacity < length)
      capacity = length;
    if (capacity > STRING_LENGTH_LIMIT)
      capacity = STRING_LENGTH_LIMIT;
    buffer = heap_alloc(sizeof(*buffer) + capacity * sizeof(uint16_t));
    buffer->capacity = capacity;
    memcpy(buffer->units, left->units, left->len * sizeof(uint16_t));
  }
  // Even for s + s or s + prefix, the source ends at or before the tail.
  memcpy(buffer->units + left->len, right->units,
         right->len * sizeof(uint16_t));
  buffer->used = length;
  tsstr *result = heap_alloc(sizeof(*result));
  *result = (tsstr){.header = {0, 0, TSV_HEAP_STRING},
                    .len = length,
                    .units = buffer->units,
                    .buffer = buffer};
  return result;
}

static tsstr *str_concat(tsstr *left, tsstr *right) {
  if (!left->len)
    return right;
  if (!right->len)
    return left;
  uint64_t length = (uint64_t)left->len + right->len;
  if (length > STRING_LENGTH_LIMIT) {
    tsllvm_rt_throw_error("RangeError", 10, "Invalid string length", 21);
    return NULL;
  }
  if (left->buffer ||
      (left->len >= 64 && right->len < left->len && string_buffer_enabled()))
    return str_append(left, right, (uint32_t)length);
  tsstr *result = str_alloc((uint32_t)length);
  memcpy(result->units, left->units, left->len * sizeof(uint16_t));
  memcpy(result->units + left->len, right->units,
         right->len * sizeof(uint16_t));
  return result;
}
