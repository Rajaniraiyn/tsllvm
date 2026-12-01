// Buffer is an ordinary Uint8Array exotic with a distinct prototype. Slices
// and ArrayBuffer inputs reuse the original backing store.
#include <inttypes.h>

#include "tsllvm_node_buffer_codec.c"

static tsv node_buffer_ctor, node_buffer_proto, node_fast_buffer;
static tsv node_buffer_global, node_buffer_pool;
static uint64_t node_pool_base, node_pool_size;
static double node_pool_offset;
static bool node_buffer_global_set;
enum { NODE_POOL_ALIGNMENT = 64, NODE_DEFAULT_POOL_SIZE = 65536 };

#define NODE_BUFFER_NATIVE(name)                                               \
  static tsv name(tsv self __attribute__((unused)),                            \
                  tsv receiver __attribute__((unused)),                        \
                  const tsv *args __attribute__((unused)),                     \
                  uint64_t n __attribute__((unused)), NATIVE_NEW_TARGET)

static tsv node_buffer_constructor(void);

static tsview *node_uint8_view(tsv value) {
  if (!binary_brand(value, TSV_HEAP_TYPED_ARRAY))
    return NULL;
  tsview *view = (tsview *)as_object(value);
  return view->type == BIN_UINT8 ? view : NULL;
}

static tsv node_buffer_view(tsv buffer, uint64_t offset, uint64_t length) {
  node_buffer_constructor();
  return binary_new_view(node_buffer_proto, TSV_HEAP_TYPED_ARRAY, buffer,
                         offset, length, BIN_UINT8);
}

static uint64_t node_buffer_aligned_offset(tsv buffer, uint64_t alignment) {
  tsbuffer *store = (tsbuffer *)as_object(buffer);
  return (-(uintptr_t)store->bytes) & (alignment - 1);
}

static bool node_buffer_new_pool(uint64_t size) {
  uint64_t capacity = size + NODE_POOL_ALIGNMENT;
  tsv buffer =
      binary_new_buffer(array_buffer_proto, capacity, capacity, false, false);
  if (buffer == TSV_EXCEPTION)
    return false;
  ((tsbuffer *)as_object(buffer))->non_detachable = true;
  node_buffer_pool = buffer;
  node_pool_base = node_buffer_aligned_offset(buffer, NODE_POOL_ALIGNMENT);
  node_pool_size = size;
  node_pool_offset = 0;
  return true;
}

static tsv node_buffer_allocate(double requested, bool pooled,
                                uint64_t alignment) {
  node_buffer_constructor();
  uint64_t size = (uint64_t)requested;
  if (requested > 0 && pooled && alignment <= NODE_POOL_ALIGNMENT) {
    tsv configured = get_property(node_buffer_ctor, ascii("poolSize"));
    double number;
    if (!numeric_value(configured, &number))
      return TSV_EXCEPTION;
    uint32_t pool_size = (uint32_t)to_int32(number);
    if (requested < (pool_size >> 1)) {
      if (!node_buffer_pool && !node_buffer_new_pool(NODE_DEFAULT_POOL_SIZE))
        return TSV_EXCEPTION;
      if (alignment)
        node_pool_offset =
            ((uint64_t)node_pool_offset + alignment - 1) & ~(alignment - 1);
      if (requested > node_pool_size - node_pool_offset) {
        configured = get_property(node_buffer_ctor, ascii("poolSize"));
        if (!numeric_value(configured, &number))
          return TSV_EXCEPTION;
        if (!node_buffer_new_pool((uint32_t)to_int32(number)))
          return TSV_EXCEPTION;
      }
      uint64_t offset = node_pool_base + (uint64_t)node_pool_offset;
      tsbuffer *store = (tsbuffer *)as_object(node_buffer_pool);
      if (offset > store->length || size > store->length - offset)
        return binary_range_value(
            "Invalid typed array length: ", from_d(requested), NULL);
      node_pool_offset += requested;
      uint64_t end = (uint64_t)node_pool_offset;
      if (end & 7)
        node_pool_offset = (end + 7) & ~UINT64_C(7);
      return node_buffer_view(node_buffer_pool, offset, size);
    }
  }
  if (requested > 0 && alignment) {
    uint64_t capacity = size + (alignment < 8 ? 8 : alignment);
    tsv buffer =
        binary_new_buffer(array_buffer_proto, capacity, capacity, false, false);
    if (buffer == TSV_EXCEPTION)
      return buffer;
    return node_buffer_view(
        buffer, node_buffer_aligned_offset(buffer, alignment), size);
  }
  return typed_array_allocate(node_buffer_proto, BIN_UINT8, size);
}

static tsv node_buffer_allocated(uint64_t size, bool pooled) {
  return node_buffer_allocate(size, pooled, 0);
}

static bool node_buffer_size(tsv arg, double *size) {
  if (!is_num(arg)) {
    node_invalid_type("The \"size\" argument must be of type number", arg);
    return false;
  }
  double number = to_d(arg);
  if (!(number >= 0 && number <= MAX_SAFE_LENGTH)) {
    node_out_of_range("size", ">= 0 && <= 9007199254740991", arg);
    return false;
  }
  *size = number;
  return true;
}

static tsv node_buffer_from_string(tsv value, tsv encoding) {
  tsstr *text = as_str(value);
  tsnode_encoding enc = node_buffer_encoding(encoding);
  if (enc == NODE_ENCODING_UNKNOWN) {
    if (is_str(encoding) && as_str(encoding)->len)
      return node_unknown_encoding(encoding);
    enc = NODE_ENCODING_UTF8;
  }

  // Allocation commits the actual byte count after decoding. Invalid hex
  // tails and ignored base64 characters do not reserve space in the pool.
  size_t length;
  uint8_t *bytes = node_buffer_encode_alloc(text, enc, &length);
  tsv result = node_buffer_allocated(length, true);
  if (result != TSV_EXCEPTION && length)
    memcpy(typed_array_address(node_uint8_view(result), 0), bytes, length);
  free(bytes);
  return result;
}

static tsv node_buffer_from_store(tsv value, tsv start, tsv count) {
  double offset, length = 0;
  if (!numeric_value(start, &offset))
    return TSV_EXCEPTION;
  if (isnan(offset))
    offset = 0;
  tsv source_length = get_property(value, ascii("byteLength"));
  double available;
  if (!numeric_value(source_length, &available))
    return TSV_EXCEPTION;
  available -= offset;
  if (available < 0)
    return node_error_ascii("RangeError", "ERR_BUFFER_OUT_OF_BOUNDS",
                            "\"offset\" is outside of buffer bounds");
  if (count != TSV_UNDEFINED) {
    if (!numeric_value(count, &length))
      return TSV_EXCEPTION;
    if (!(length > 0))
      length = 0;
    if (length > available)
      return node_error_ascii("RangeError", "ERR_BUFFER_OUT_OF_BOUNDS",
                              "\"length\" is outside of buffer bounds");
  }
  return typed_array_over_buffer(
      node_buffer_proto, BIN_UINT8, value, from_d(offset),
      count == TSV_UNDEFINED ? count : from_d(length));
}

static tsv node_buffer_from_array_like(tsv value, tsv count) {
  uint64_t size = 0;
  if (is_num(count) && to_d(count) > 0) {
    double length = trunc(to_d(count));
    size = length > MAX_SAFE_LENGTH ? MAX_SAFE_LENGTH : (uint64_t)length;
  }
  tsv result = node_buffer_allocated(size, true);
  if (result == TSV_EXCEPTION)
    return result;
  tsview *view = node_uint8_view(result);
  for (uint64_t i = 0; i < size; ++i)
    if (!typed_array_write(view, (double)i, indexed_get(value, i, false)))
      return TSV_EXCEPTION;
  return result;
}

static tsv node_buffer_from_value(tsv value, tsv encoding_or_offset,
                                  tsv length) {
  for (;;) {
    if (is_str(value))
      return node_buffer_from_string(value, encoding_or_offset);
    if (!is_object(value) || is_function(value))
      break;
    if (binary_brand(value, TSV_HEAP_BUFFER))
      return node_buffer_from_store(value, encoding_or_offset, length);
    tsv method = get_property(value, ascii("valueOf"));
    if (method == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    if (truthy(method)) {
      if (!is_function(method))
        return type_error("value.valueOf is not a function");
      tsv primitive = call_js(method, value, NULL, 0);
      if (primitive == TSV_EXCEPTION)
        return primitive;
      if (primitive != value &&
          (is_str(primitive) ||
           (is_object(primitive) && !is_function(primitive)))) {
        value = primitive;
        continue;
      }
    }
    tsv size = get_property(value, ascii("length"));
    if (size == TSV_EXCEPTION)
      return size;
    if (size == TSV_UNDEFINED) {
      tsv store = get_property(value, ascii("buffer"));
      if (store == TSV_EXCEPTION)
        return store;
      if (binary_brand(store, TSV_HEAP_BUFFER))
        return node_buffer_allocated(0, false);
    } else {
      size = get_property(value, ascii("length"));
      if (size == TSV_EXCEPTION)
        return size;
      if (is_num(size))
        size = get_property(value, ascii("length"));
      return size == TSV_EXCEPTION ? size
                                   : node_buffer_from_array_like(value, size);
    }
    tsv type = get_property(value, ascii("type"));
    if (type == TSV_EXCEPTION)
      return type;
    if (codec_matches(type, "Buffer")) {
      tsv data = get_property(value, ascii("data"));
      if (data == TSV_EXCEPTION)
        return data;
      tsv array = is_array_exotic(data, "IsArray");
      if (array == TSV_EXCEPTION)
        return array;
      if (array == TSV_TRUE) {
        data = get_property(value, ascii("data"));
        if (data == TSV_EXCEPTION)
          return data;
        tsv count = get_property(data, ascii("length"));
        return count == TSV_EXCEPTION
                   ? count
                   : node_buffer_from_array_like(data, count);
      }
    }
    method = get_property(value, well_known_toPrimitive());
    if (method == TSV_EXCEPTION)
      return method;
    if (is_function(method)) {
      tsv hint = from_str(ascii("string"));
      method = get_property(value, well_known_toPrimitive());
      if (method == TSV_EXCEPTION)
        return method;
      if (!is_function(method))
        return type_error("value[SymbolToPrimitive] is not a function");
      tsv primitive = call_js(method, value, &hint, 1);
      if (primitive == TSV_EXCEPTION)
        return primitive;
      if (is_str(primitive))
        return node_buffer_from_string(primitive, encoding_or_offset);
    }
    break;
  }
  return node_invalid_type(
      "The first argument must be of type string or an instance of Buffer, "
      "ArrayBuffer, or Array or an Array-like Object",
      value);
}

NODE_BUFFER_NATIVE(node_buffer_from) {
  return node_buffer_from_value(array_argument(args, n, 0),
                                array_argument(args, n, 1),
                                array_argument(args, n, 2));
}

static tsv node_buffer_fill_bytes(tsv receiver, tsv fill, tsv encoding,
                                  uint64_t start, uint64_t end) {
  tsview *view = node_uint8_view(receiver);
  uint8_t *out = typed_array_address(view, start);
  if (is_str(fill)) {
    tsnode_encoding enc = node_buffer_encoding(encoding);
    if (enc == NODE_ENCODING_UNKNOWN) {
      if (is_str(encoding) && as_str(encoding)->len)
        return node_unknown_encoding(encoding);
      if (!is_str(encoding) && encoding != TSV_UNDEFINED)
        return node_invalid_type(
            "The \"encoding\" argument must be of type string", encoding);
      enc = NODE_ENCODING_UTF8;
    }
    tsstr *text = as_str(fill);
    if (!text->len) {
      memset(out, 0, end - start);
      return receiver;
    }
    size_t length;
    uint8_t *bytes = node_buffer_encode_alloc(text, enc, &length);
    if (!length) {
      free(bytes);
      CONSOLE_LINE(message);
      put_cstr(&message, "The argument 'value' is invalid. Received ");
      put_quoted(&message, text->units, text->len);
      tsv error = node_error("TypeError", "ERR_INVALID_ARG_VALUE", &message);
      dispose_line(&message);
      return error;
    }
    for (uint64_t i = 0; i < end - start; ++i)
      out[i] = bytes[i % length];
    free(bytes);
  } else if (node_uint8_view(fill)) {
    tsview *pattern = node_uint8_view(fill);
    uint64_t length = typed_array_length(pattern);
    if (!length)
      return node_error_ascii(
          "TypeError", "ERR_INVALID_ARG_VALUE",
          "The argument 'value' is invalid. Received <Buffer >");
    uint64_t written = end - start;
    if (written > length)
      written = length;
    memmove(out, typed_array_address(pattern, 0), written);
    for (uint64_t i = written; i < end - start; ++i)
      out[i] = out[i % written];
  } else {
    double value;
    if (!numeric_value(fill, &value))
      return TSV_EXCEPTION;
    uint64_t live;
    if (!view_byte_length(view, &live) || end > live)
      return node_error_ascii("RangeError", "ERR_BUFFER_OUT_OF_BOUNDS",
                              "Attempt to access memory outside buffer bounds");
    memset(typed_array_address(view, start), (uint8_t)to_int32(value),
           end - start);
  }
  return receiver;
}

NODE_BUFFER_NATIVE(node_buffer_alloc) {
  double requested;
  if (!node_buffer_size(array_argument(args, n, 0), &requested))
    return TSV_EXCEPTION;
  uint64_t size = (uint64_t)requested;
  tsv result = node_buffer_allocated(size, false);
  tsv fill = array_argument(args, n, 1);
  if (result == TSV_EXCEPTION || !size || fill == TSV_UNDEFINED)
    return result;
  return node_buffer_fill_bytes(result, fill, array_argument(args, n, 2), 0,
                                size);
}

#include "tsllvm_node_buffer_unsafe.c"

NODE_BUFFER_NATIVE(node_buffer_call) {
  tsv arg = array_argument(args, n, 0);
  const char *name = is_num(arg) ? "alloc" : "from";
  if (is_num(arg) && is_str(array_argument(args, n, 1)))
    return node_invalid_type("The \"string\" argument must be of type string",
                             arg);
  tsv method = get_property(node_buffer_ctor, ascii(name));
  if (method == TSV_EXCEPTION)
    return method;
  if (!is_function(method))
    return type_error(is_num(arg) ? "Buffer.alloc is not a function"
                                  : "Buffer.from is not a function");
  return call_js(method, node_buffer_ctor, args, is_num(arg) ? (n ? 1 : 0) : n);
}

NODE_BUFFER_NATIVE(node_fast_buffer_construct) {
  return typed_array_construct(args, n, new_target, BIN_UINT8);
}

NODE_BUFFER_NATIVE(node_fast_buffer_call) {
  return type_error(
      "Class constructor FastBuffer cannot be invoked without 'new'");
}

NODE_BUFFER_NATIVE(node_buffer_species) { return node_fast_buffer; }

NODE_BUFFER_NATIVE(node_buffer_is_buffer) {
  tsv value = array_argument(args, n, 0);
  return tsllvm_rt_instanceof(value, node_buffer_ctor);
}

NODE_BUFFER_NATIVE(node_buffer_is_encoding) {
  return from_bool(node_buffer_encoding(array_argument(args, n, 0)) !=
                   NODE_ENCODING_UNKNOWN);
}

NODE_BUFFER_NATIVE(node_buffer_byte_length) {
  tsv value = array_argument(args, n, 0);
  if (is_str(value)) {
    tsnode_encoding encoding = node_buffer_encoding(array_argument(args, n, 1));
    return from_d((double)node_buffer_encoded_size(
        as_str(value), encoding ? encoding : NODE_ENCODING_UTF8));
  }
  if (binary_brand(value, TSV_HEAP_BUFFER) ||
      binary_brand(value, TSV_HEAP_TYPED_ARRAY) ||
      binary_brand(value, TSV_HEAP_DATA_VIEW))
    return get_property(value, ascii("byteLength"));
  return node_invalid_type(
      "The \"string\" argument must be of type string or an instance of Buffer "
      "or ArrayBuffer",
      value);
}

static int node_buffer_compare_bytes(tsview *a, uint64_t a_start,
                                     uint64_t a_size, tsview *b,
                                     uint64_t b_start, uint64_t b_size) {
  uint64_t common = a_size < b_size ? a_size : b_size;
  int order = common ? memcmp(typed_array_address(a, a_start),
                              typed_array_address(b, b_start), common)
                     : 0;
  return order ? (order > 0 ? 1 : -1) : (a_size > b_size) - (a_size < b_size);
}

NODE_BUFFER_NATIVE(node_buffer_compare) {
  tsv first = array_argument(args, n, 0), second = array_argument(args, n, 1);
  tsview *a = node_uint8_view(first), *b = node_uint8_view(second);
  if (!a)
    return node_invalid_type(
        "The \"buf1\" argument must be an instance of Buffer or Uint8Array",
        first);
  if (!b)
    return node_invalid_type(
        "The \"buf2\" argument must be an instance of Buffer or Uint8Array",
        second);
  return from_d(node_buffer_compare_bytes(a, 0, typed_array_length(a), b, 0,
                                          typed_array_length(b)));
}

static tsv node_buffer_list_item(tsv list, uint64_t i) {
  tsv value = indexed_get(list, i, false);
  if (value == TSV_EXCEPTION || node_uint8_view(value))
    return value;
  char name[32];
  snprintf(name, sizeof name, "list[%" PRIu64 "]", i);
  return node_invalid_named_type(name, "argument",
                                 "an instance of Buffer or Uint8Array", value);
}

NODE_BUFFER_NATIVE(node_buffer_concat) {
  tsv list = array_argument(args, n, 0);
  tsv array = is_array_exotic(list, "IsArray");
  if (array == TSV_EXCEPTION)
    return array;
  if (!truthy(array))
    return node_invalid_type(
        "The \"list\" argument must be an instance of Array", list);
  uint64_t count;
  if (!array_length_of(list, &count, NULL))
    return TSV_EXCEPTION;
  if (!count)
    return node_buffer_allocated(0, false);
  tsv length_arg = array_argument(args, n, 1);
  uint64_t length = 0;
  if (length_arg != TSV_UNDEFINED &&
      !node_validate_uint(length_arg, "length", MAX_SAFE_LENGTH, &length))
    return TSV_EXCEPTION;
  for (uint64_t i = 0; i < count; ++i) {
    tsv item = node_buffer_list_item(list, i);
    if (item == TSV_EXCEPTION)
      return item;
    if (length_arg == TSV_UNDEFINED) {
      uint64_t size = typed_array_length(node_uint8_view(item));
      if (size > MAX_SAFE_LENGTH - length)
        return range_error("Invalid typed array length");
      length += size;
    }
  }
  tsv result = node_buffer_allocated(length, true);
  if (result == TSV_EXCEPTION)
    return result;
  tsview *destination = node_uint8_view(result);
  uint64_t offset = 0;
  for (uint64_t i = 0; i < count; ++i) {
    tsv item = indexed_get(list, i, false);
    if (item == TSV_EXCEPTION)
      return item;
    tsview *source = node_uint8_view(item);
    if (!source)
      return type_error("this is not a typed array.");
    uint64_t size = typed_array_length(source);
    if (size > length - offset) {
      if (length_arg == TSV_UNDEFINED)
        return range_error("offset is out of bounds");
      size = length - offset;
    }
    if (size)
      memmove(typed_array_address(destination, offset),
              typed_array_address(source, 0), size);
    offset += size;
    if (length_arg != TSV_UNDEFINED && offset == length)
      break;
  }
  if (offset < length)
    memset(typed_array_address(destination, offset), 0, length - offset);
  return result;
}

static bool node_buffer_relative(tsv value, uint64_t length, uint64_t *out) {
  double offset;
  if (!numeric_value(value, &offset))
    return false;
  offset = integer_or_zero(offset);
  if (offset < 0)
    offset += (double)length;
  *out = offset <= 0 ? 0 : offset >= length ? length : (uint64_t)offset;
  return true;
}

NODE_BUFFER_NATIVE(node_buffer_subarray) {
  if (!binary_brand(receiver, TSV_HEAP_TYPED_ARRAY))
    return type_error("Method get TypedArray.prototype.length called on "
                      "incompatible receiver");
  uint64_t count = typed_array_length((tsview *)as_object(receiver));
  uint64_t start, end = count;
  if (!node_buffer_relative(array_argument(args, n, 0), count, &start))
    return TSV_EXCEPTION;
  tsv end_arg = array_argument(args, n, 1);
  if (end_arg != TSV_UNDEFINED && !node_buffer_relative(end_arg, count, &end))
    return TSV_EXCEPTION;
  tsv buffer = get_property(receiver, ascii("buffer"));
  if (buffer == TSV_EXCEPTION)
    return buffer;
  tsv offset_arg = get_property(receiver, ascii("byteOffset"));
  if (offset_arg == TSV_EXCEPTION)
    return offset_arg;
  tsv offset = tsllvm_rt_binary_add(offset_arg, from_d((double)start));
  if (offset == TSV_EXCEPTION)
    return offset;
  tsv actual[] = {buffer, offset,
                  from_d((double)(end > start ? end - start : 0))};
  return typed_array_construct(actual, 3, node_fast_buffer, BIN_UINT8);
}

NODE_BUFFER_NATIVE(node_buffer_slice) {
  tsv method = get_property(receiver, ascii("subarray"));
  if (method == TSV_EXCEPTION)
    return method;
  if (!is_function(method))
    return type_error("this.subarray is not a function");
  tsv bounds[] = {array_argument(args, n, 0), array_argument(args, n, 1)};
  return call_js(method, receiver, bounds, 2);
}

NODE_BUFFER_NATIVE(node_buffer_to_string) {
  tsview *view = node_uint8_view(receiver);
  if (!view)
    return type_error("argument must be a buffer");
  uint64_t count = typed_array_length(view);
  double from, until = (double)count;
  if (!numeric_value(array_argument(args, n, 1), &from))
    return TSV_EXCEPTION;
  if (from >= count)
    return from_str(empty_string());
  from = integer_or_zero(from);
  if (from < 0)
    from = 0;
  tsv end = array_argument(args, n, 2);
  if (end != TSV_UNDEFINED && !numeric_value(end, &until))
    return TSV_EXCEPTION;
  until = fmin(integer_or_zero(until), (double)count);
  if (until <= from)
    return from_str(empty_string());
  tsv encoding = array_argument(args, n, 0);
  tsnode_encoding enc = encoding == TSV_UNDEFINED
                            ? NODE_ENCODING_UTF8
                            : node_buffer_encoding(encoding);
  if (!enc && !is_str(encoding)) {
    tsv text = tsllvm_rt_binary_add(encoding, from_str(empty_string()));
    if (text == TSV_EXCEPTION)
      return text;
    enc = node_buffer_encoding(text);
  }
  if (!enc)
    return node_unknown_encoding(encoding);
  uint64_t live = typed_array_length(view);
  if (until > live)
    return node_error_ascii("RangeError", "ERR_BUFFER_OUT_OF_BOUNDS",
                            "Attempt to access memory outside buffer bounds");
  return node_buffer_decode(typed_array_address(view, (uint64_t)from),
                            (uint64_t)(until - from), enc);
}

NODE_BUFFER_NATIVE(node_buffer_to_json) {
  if (!binary_brand(receiver, TSV_HEAP_TYPED_ARRAY))
    return type_error("Method get TypedArray.prototype.length called on "
                      "incompatible receiver");
  tsview *view = (tsview *)as_object(receiver);
  uint64_t length = typed_array_length(view);
  tsv data = tsllvm_rt_array_new();
  for (uint64_t i = 0; i < length; ++i)
    tsllvm_rt_array_append(data, typed_array_read(view, i));
  tsv result = tsllvm_rt_object_new();
  define(as_object(result), ascii("type"), from_str(ascii("Buffer")),
         DATA_PROPERTY);
  define(as_object(result), ascii("data"), data, DATA_PROPERTY);
  return result;
}

NODE_BUFFER_NATIVE(node_buffer_get) {
  return node_buffer_global_set ? node_buffer_global
                                : node_buffer_constructor();
}

NODE_BUFFER_NATIVE(node_buffer_set) {
  node_buffer_global_set = true;
  node_buffer_global = array_argument(args, n, 0);
  return TSV_UNDEFINED;
}

#include "tsllvm_node_buffer_numeric.c"

static tsv node_buffer_constructor(void) {
  if (node_buffer_ctor)
    return node_buffer_ctor;
  node_buffer_proto =
      object_new(binary_array_prototypes[BIN_UINT8], TSV_HEAP_OBJECT);
  node_buffer_ctor =
      builtin_constructor(node_buffer_call, node_buffer_call, "Buffer", 3, 0);
  as_object(node_buffer_ctor)->properties.prototype =
      binary_array_constructors[BIN_UINT8];
  define(as_object(node_buffer_ctor), key_prototype(), node_buffer_proto,
         WRITABLE);
  define(as_object(node_buffer_proto), key_constructor(), node_buffer_ctor,
         WRITABLE | CONFIGURABLE);
  node_fast_buffer = builtin_constructor(
      node_fast_buffer_call, node_fast_buffer_construct, "FastBuffer", 0, 0);
  as_object(node_fast_buffer)->properties.prototype =
      binary_array_constructors[BIN_UINT8];
  define(as_object(node_fast_buffer), key_prototype(), node_buffer_proto, 0);
  builtin_getter(node_buffer_ctor, well_known_species(), node_buffer_species,
                 "get");
  define(as_object(node_buffer_ctor), ascii("poolSize"),
         from_d(NODE_DEFAULT_POOL_SIZE), DATA_PROPERTY);
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define NODE_BUFFER_METHOD(owner, name, arity, call)                           \
  define(as_object(node_buffer_##owner), ascii(#name),                         \
         native(call, #name, arity), DATA_PROPERTY);
#define NODE_BUFFER_FACTORY(name, arity, call)                                 \
  {                                                                            \
    tsv function = native(call, #name, arity);                                 \
    as_function(function)->ordinary = true;                                    \
    define(as_object(node_buffer_ctor), ascii(#name), function,                \
           DATA_PROPERTY);                                                     \
  }
#define NODE_BUFFER_NUMBER(name, arity, label, kind, width, little, write)     \
  define(as_object(node_buffer_proto), ascii(#name),                           \
         native(node_buf_##name, label, arity), DATA_PROPERTY);
#define NODE_BUFFER_ALIAS(owner, name, original)                               \
  define(as_object(node_buffer_##owner), ascii(#name),                         \
         get_property(node_buffer_##owner, ascii(#original)), DATA_PROPERTY);
#include "tsllvm_intrinsics.def"
#undef NODE_BUFFER_ALIAS
#undef NODE_BUFFER_METHOD
#undef NODE_BUFFER_FACTORY
#undef NODE_BUFFER_NUMBER
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
  return node_buffer_ctor;
}

static tsv load_node_buffer(void) {
  init_intrinsics();
  tsv object = tsllvm_rt_object_new();
  define(as_object(object), ascii("Buffer"), node_buffer_constructor(),
         DATA_PROPERTY);
  return object;
}

#undef NODE_BUFFER_NATIVE
