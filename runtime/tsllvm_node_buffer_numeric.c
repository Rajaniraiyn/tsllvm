// The checked fast path uses the existing Uint8Array view and endian codecs.
// Borrowed methods can also operate through indexed JavaScript properties.
typedef enum {
  NODE_UNSIGNED,
  NODE_SIGNED,
  NODE_BIG_UNSIGNED,
  NODE_BIG_SIGNED,
  NODE_FLOAT,
} tsnode_numeric_kind;

static tsv node_numeric_bounds(tsv receiver, tsv offset, unsigned width) {
  double start = to_d(offset);
  tsv raw_length = tsllvm_rt_object_get(receiver, from_str(key_length()), NULL);
  double length;
  if (!numeric_value(raw_length, &length))
    return TSV_EXCEPTION;
  if (isnan(start) || trunc(start) != start)
    return node_out_of_range("offset", "an integer", offset);
  double max = length - width;
  if (max < 0)
    return node_error_ascii("RangeError", "ERR_BUFFER_OUT_OF_BOUNDS",
                            "Attempt to access memory outside buffer bounds");
  char range[128], bound[40];
  int written = num_format(max, bound);
  snprintf(range, sizeof range, ">= 0 and <= %.*s", written, bound);
  return node_out_of_range("offset", range, offset);
}

static uint8_t *node_numeric_address(tsv receiver, double offset,
                                     unsigned width) {
  tsview *view = node_uint8_view(receiver);
  if (!view || !isfinite(offset) || offset < 0 || trunc(offset) != offset)
    return NULL;
  uint64_t length = typed_array_length(view);
  if (width > length || offset > length - width)
    return NULL;
  return typed_array_address(view, (uint64_t)offset);
}

static tsv node_numeric_elements(tsv receiver, tsv offset, unsigned width,
                                 tsv *elements) {
  elements[0] = tsllvm_rt_object_get(receiver, offset, NULL);
  if (elements[0] == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  if (width > 1) {
    elements[width - 1] =
        tsllvm_rt_object_get(receiver, from_d(to_d(offset) + width - 1), NULL);
    if (elements[width - 1] == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
  if (elements[0] == TSV_UNDEFINED || elements[width - 1] == TSV_UNDEFINED)
    return node_numeric_bounds(receiver, offset, width);
  return TSV_UNDEFINED;
}

static tsv node_numeric_decode(tsnode_numeric_kind kind, unsigned width,
                               uint64_t bits) {
  if (kind == NODE_FLOAT)
    return binary_decode(width == 4 ? BIN_FLOAT32 : BIN_FLOAT64, bits);
  if (kind == NODE_BIG_SIGNED || kind == NODE_BIG_UNSIGNED)
    return binary_decode(kind == NODE_BIG_SIGNED ? BIN_BIGINT64 : BIN_BIGUINT64,
                         bits);
  unsigned shift = width * 8;
  if (kind == NODE_SIGNED && (bits & (UINT64_C(1) << (shift - 1))))
    return from_d((double)bits - (double)(UINT64_C(1) << shift));
  return from_d((double)bits);
}

static tsv node_numeric_read(tsv receiver, tsv offset, tsnode_numeric_kind kind,
                             unsigned width, bool little) {
  if (!is_num(offset))
    return node_invalid_named_type("offset", "argument", "of type number",
                                   offset);
  double start = to_d(offset);
  uint8_t *address = node_numeric_address(receiver, start, width);
  if (address)
    return node_numeric_decode(kind, width,
                               binary_load(address, width, little));
  tsv elements[8];
  if (node_numeric_elements(receiver, offset, width, elements) == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  if (width == 1 && kind == NODE_UNSIGNED)
    return elements[0];
  uint8_t bytes[8];
  for (unsigned i = 0; i < width; ++i) {
    tsv value = elements[0];
    if (i)
      value = i == width - 1
                  ? elements[i]
                  : tsllvm_rt_object_get(receiver, from_d(start + i), NULL);
    double number;
    if (!numeric_value(value, &number))
      return TSV_EXCEPTION;
    bytes[i] = (uint8_t)to_int32(number);
  }
  return node_numeric_decode(kind, width, binary_load(bytes, width, little));
}

static tsv node_numeric_range_error(tsv value, tsnode_numeric_kind kind,
                                    unsigned width, int64_t min, int64_t max) {
  char range[128];
  bool big = kind == NODE_BIG_SIGNED || kind == NODE_BIG_UNSIGNED;
  bool sign = kind == NODE_SIGNED || kind == NODE_BIG_SIGNED;
  if (width <= 4) {
    snprintf(range, sizeof range, ">= %" PRId64 " and <= %" PRId64, min, max);
  } else if (sign) {
    const char *suffix = big ? "n" : "";
    unsigned bits = width * 8 - 1;
    snprintf(range, sizeof range, ">= -(2%s ** %u%s) and < 2%s ** %u%s", suffix,
             bits, suffix, suffix, bits, suffix);
  } else {
    const char *suffix = big ? "n" : "";
    snprintf(range, sizeof range, ">= 0%s and < 2%s ** %u%s", suffix, suffix,
             width * 8, suffix);
  }
  return node_out_of_range("value", range, value);
}

static bool node_big_numeric_range(tsv value, tsnode_numeric_kind kind,
                                   unsigned width) {
  bool sign = kind == NODE_BIG_SIGNED;
  tsv min = sign ? big_from_i64(INT64_MIN) : bigint_immediate(0);
  tsv max = big_from_u64(sign ? INT64_MAX : UINT64_MAX);
  tsv above = tsllvm_rt_binary_gt(value, max);
  if (above == TSV_EXCEPTION)
    return false;
  tsv below = above == TSV_TRUE ? TSV_FALSE : tsllvm_rt_binary_lt(value, min);
  if (below == TSV_EXCEPTION)
    return false;
  if (above == TSV_TRUE || below == TSV_TRUE) {
    node_numeric_range_error(value, kind, width, 0, 0);
    return false;
  }
  return true;
}

static tsv node_numeric_write(tsv receiver, tsv value, tsv offset,
                              tsnode_numeric_kind kind, unsigned width,
                              bool little) {
  bool big = kind == NODE_BIG_SIGNED || kind == NODE_BIG_UNSIGNED;
  double number = 0;
  if (!big && !numeric_value(value, &number))
    return TSV_EXCEPTION;
  if (width == 1 && !is_num(offset))
    return node_invalid_named_type("offset", "argument", "of type number",
                                   offset);
  if (big) {
    if (!node_big_numeric_range(value, kind, width))
      return TSV_EXCEPTION;
  } else if (kind != NODE_FLOAT) {
    uint64_t half = UINT64_C(1) << (8 * width - (kind == NODE_SIGNED));
    int64_t min = kind == NODE_SIGNED ? -(int64_t)half : 0;
    int64_t max = (int64_t)half - 1;
    if (number < min || number > max)
      return node_numeric_range_error(from_d(number), kind, width, min, max);
  }
  if (!is_num(offset))
    return node_invalid_named_type("offset", "argument", "of type number",
                                   offset);
  double start = to_d(offset);
  uint8_t *address = node_numeric_address(receiver, start, width);
  if (!address) {
    tsv elements[8];
    if (node_numeric_elements(receiver, offset, width, elements) ==
        TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }

  uint64_t bits;
  if (big) {
    if (!is_bigint(value))
      return big_mixed();
    bits = binary_encode_bigint(value);
  } else if (kind == NODE_FLOAT) {
    bits =
        binary_encode(width == 4 ? BIN_FLOAT32 : BIN_FLOAT64, from_d(number));
  } else {
    bits = (uint32_t)to_int32(number);
    if (width > 4)
      bits |= (uint64_t)(uint32_t)to_int32(floor(number / 4294967296.0)) << 32;
  }
  if (address) {
    binary_store(address, width, little, bits);
  } else {
    uint8_t bytes[8];
    binary_store(bytes, width, little, bits);
    for (unsigned i = 0; i < width; ++i)
      if (tsllvm_rt_object_set(receiver, from_d(start + i), from_d(bytes[i]),
                               true) == TSV_EXCEPTION)
        return TSV_EXCEPTION;
  }
  return from_d(start + width);
}

static tsv node_numeric_call(tsv receiver, const tsv *args, uint64_t count,
                             tsnode_numeric_kind kind, unsigned width,
                             bool little, bool write) {
  tsv offset = array_argument(args, count, write ? 1 : 0);
  if (!width) {
    if (!write && offset == TSV_UNDEFINED)
      return node_invalid_named_type("offset", "argument", "of type number",
                                     offset);
    tsv width_arg = array_argument(args, count, write ? 2 : 1);
    if (!is_num(width_arg))
      return node_invalid_named_type("byteLength", "argument", "of type number",
                                     width_arg);
    double bytes = to_d(width_arg);
    if (isnan(bytes) || trunc(bytes) != bytes)
      return node_out_of_range("byteLength", "an integer", width_arg);
    if (bytes < 1 || bytes > 6)
      return node_out_of_range("byteLength", ">= 1 and <= 6", width_arg);
    width = (unsigned)bytes;
  } else if (offset == TSV_UNDEFINED) {
    offset = from_d(0);
  }
  if (write)
    return node_numeric_write(receiver, array_argument(args, count, 0), offset,
                              kind, width, little);
  return node_numeric_read(receiver, offset, kind, width, little);
}

#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define NODE_BUFFER_NUMBER(name, arity, label, kind, width, little, write)     \
  NODE_BUFFER_NATIVE(node_buf_##name) {                                        \
    return node_numeric_call(receiver, args, n, NODE_##kind, width, little,    \
                             write);                                           \
  }
#include "tsllvm_intrinsics.def"
#undef NODE_BUFFER_NUMBER
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
