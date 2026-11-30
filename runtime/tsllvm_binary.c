// Included after object and iterator dispatch. Backing storage owns bytes and
// views retain its identity, so resizing and detaching affect every alias.
static const struct {
  const char *name;
  unsigned shift;
} binary_elements[BIN_TYPE_COUNT] = {
    [BIN_INT8] = {"Int8Array", 0},
    [BIN_UINT8] = {"Uint8Array", 0},
    [BIN_UINT8_CLAMPED] = {"Uint8ClampedArray", 0},
    [BIN_INT16] = {"Int16Array", 1},
    [BIN_UINT16] = {"Uint16Array", 1},
    [BIN_INT32] = {"Int32Array", 2},
    [BIN_UINT32] = {"Uint32Array", 2},
    [BIN_FLOAT16] = {"Float16Array", 1},
    [BIN_FLOAT32] = {"Float32Array", 2},
    [BIN_FLOAT64] = {"Float64Array", 3},
    [BIN_BIGINT64] = {"BigInt64Array", 3},
    [BIN_BIGUINT64] = {"BigUint64Array", 3},
};

RT_INLINE unsigned binary_element_size(tselement_type type) {
  return 1u << binary_elements[type].shift;
}

static const char *typed_array_name(tsview *view) {
  return binary_elements[view->type].name;
}

static tsv binary_type_error(const char *message) {
  type_error(message);
  return TSV_EXCEPTION;
}

static tsv binary_range_error(const char *message) {
  tsllvm_rt_throw_error("RangeError", 10, message, strlen(message));
  return TSV_EXCEPTION;
}

static tsv binary_range_value(const char *prefix, tsv value,
                              const char *suffix) {
  tsstr *message = str_concat(ascii(prefix), diagnostic_value(value));
  if (message && suffix)
    message = str_concat(message, ascii(suffix));
  if (message) {
    tsllvm_rt_error_constructor(RANGE_ERROR);
    tsllvm_rt_raise(make_error(RANGE_ERROR, from_str(message), TSV_UNDEFINED));
  }
  return TSV_EXCEPTION;
}

static double binary_integer(double n) { return isnan(n) ? 0 : trunc(n); }

static bool binary_index_valid(double integer) {
  return integer >= 0 && integer <= MAX_SAFE_LENGTH;
}

static bool binary_index(tsv value, uint64_t *index, const char *error) {
  double n;
  if (!numeric_value(value, &n))
    return false;
  n = binary_integer(n);
  if (!binary_index_valid(n)) {
    binary_range_error(error);
    return false;
  }
  *index = (uint64_t)n;
  return true;
}

static bool binary_numeric_key(tsstr *key, double *index) {
  if (symbol_key(key))
    return false;
  uint32_t small = array_index(key);
  if (small != UINT32_MAX) {
    *index = small;
    return true;
  }
  if (key->len == 2 && key->units[0] == '-' && key->units[1] == '0') {
    *index = -0.0;
    return true;
  }
  if (!key->len || key->len >= 40)
    return false;
  uint16_t first = key->units[0];
  if ((first < '0' || first > '9') && first != '-' && first != 'I' &&
      first != 'N')
    return false;
  double n = str_to_num(key);
  char spelling[40];
  int length = num_format(n, spelling);
  if ((uint32_t)length != key->len)
    return false;
  for (int i = 0; i < length; i++)
    if (key->units[i] != (unsigned char)spelling[i])
      return false;
  *index = n;
  return true;
}

RT_INLINE tsbuffer *view_buffer(tsview *view) {
  return (tsbuffer *)as_object(view->buffer);
}

RT_INLINE bool view_byte_length(tsview *view, uint64_t *length) {
  tsbuffer *buffer = view_buffer(view);
  if (buffer->detached || view->offset > buffer->length)
    return false;
  uint64_t available = buffer->length - view->offset;
  if (view->length != UINT64_MAX) {
    if (view->length > available)
      return false;
    available = view->length;
  }
  *length = available;
  return true;
}

RT_INLINE uint64_t typed_array_length(tsview *view) {
  uint64_t bytes;
  return view_byte_length(view, &bytes)
             ? bytes >> binary_elements[view->type].shift
             : 0;
}

RT_INLINE bool binary_valid_index(tsview *view, double index) {
  return index >= 0 && index < (double)typed_array_length(view) &&
         !signbit(index) && trunc(index) == index;
}

static tsstr *well_known_species(void);

static bool binary_brand(tsv value, tsheapkind brand) {
  return RT_LINKED(TSLLVM_LINK_BINARY) && has_object_kind(value, brand);
}

static bool typed_array_validate(tsv value, uint64_t *length,
                                 const char *name) {
  if (!binary_brand(value, TSV_HEAP_TYPED_ARRAY)) {
    type_error("this is not a typed array.");
    return false;
  }
  tsview *view = (tsview *)as_object(value);
  uint64_t bytes;
  if (!view_byte_length(view, &bytes)) {
    PROPERTY_ERROR(ascii("Cannot perform %TypedArray%.prototype."), ascii(name),
                   ascii(" on a detached or out-of-bounds ArrayBuffer"));
    return false;
  }
  *length = bytes >> binary_elements[view->type].shift;
  return true;
}

static bool typed_array_iterator_length(tsv value, uint64_t *length) {
  tsview *view = (tsview *)as_object(value);
  uint64_t bytes;
  if (!view_byte_length(view, &bytes)) {
    type_error("Cannot perform Array Iterator.prototype.next on a detached or "
               "out-of-bounds ArrayBuffer");
    return false;
  }
  *length = bytes >> binary_elements[view->type].shift;
  return true;
}

static uint64_t binary_load(const uint8_t *address, unsigned size,
                            bool little) {
  uint64_t bits = 0;
  for (unsigned i = 0; i < size; i++)
    bits |= (uint64_t)address[little ? i : size - 1 - i] << (8 * i);
  return bits;
}

static void binary_store(uint8_t *address, unsigned size, bool little,
                         uint64_t bits) {
  for (unsigned i = 0; i < size; i++)
    address[little ? i : size - 1 - i] = (uint8_t)(bits >> (8 * i));
}

#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define NATIVE_LITTLE_ENDIAN true
#else
#define NATIVE_LITTLE_ENDIAN false
#endif

static double read_half(uint16_t bits) {
  unsigned exponent = (bits >> 10) & 31, fraction = bits & 1023;
  double x = exponent == 31 ? (fraction ? NAN : INFINITY)
             : exponent     ? ldexp(1024 + fraction, (int)exponent - 25)
                            : ldexp(fraction, -24);
  return bits & 0x8000 ? -x : x;
}

// Round directly from binary64 to binary16 to avoid double rounding through
// binary32. The integer conversion is exact after the half-even tie check.
static uint32_t binary_round_even(double n) {
  uint32_t low = (uint32_t)n;
  double fraction = n - low;
  return low + (fraction > 0.5 || (fraction == 0.5 && (low & 1)));
}

static uint16_t write_half(double number) {
  if (isnan(number))
    return 0x7e00;
  unsigned sign = signbit(number) ? 0x8000 : 0;
  double absolute = fabs(number);
  if (absolute >= 65520)
    return sign | 0x7c00;
  if (absolute < 0x1p-14)
    return sign | binary_round_even(ldexp(absolute, 24));
  int exponent;
  double fraction = frexp(absolute, &exponent);
  return sign |
         (((exponent + 13) << 10) + binary_round_even(ldexp(fraction, 11)));
}

static tsv bigint_convert(tsv value, bool allow_number);

static bool binary_bigint_type(tselement_type type) {
  return type == BIN_BIGINT64 || type == BIN_BIGUINT64;
}

static bool binary_same_content(tselement_type a, tselement_type b) {
  if (binary_bigint_type(a) == binary_bigint_type(b))
    return true;
  type_error("Cannot mix BigInt and other types, use explicit conversions");
  return false;
}

static tsv binary_convert(tselement_type type, tsv value) {
  if (binary_bigint_type(type))
    return bigint_convert(value, false);
  return tsllvm_rt_unary_plus(value);
}

static tsv binary_decode_bigint(uint64_t bits, bool signed_value) {
  bool negative = signed_value && (bits >> 63);
  uint64_t magnitude = negative ? -bits : bits;
  uint32_t digits[] = {(uint32_t)magnitude, (uint32_t)(magnitude >> 32)};
  return big_box(digits, 2, negative);
}

static uint64_t binary_encode_bigint(tsv value) {
  if (is_small_bigint(value))
    return (uint64_t)bigint_small(value);
  uint32_t scratch[2];
  bigview v = bigint_view(value, scratch);
  uint64_t low = big_digit(v, 0) | ((uint64_t)big_digit(v, 1) << 32);
  return v.negative ? -low : low;
}

static tsv binary_decode(tselement_type type, uint64_t bits) {
  switch (type) {
  case BIN_BIGINT64:
    return binary_decode_bigint(bits, true);
  case BIN_BIGUINT64:
    return binary_decode_bigint(bits, false);
  case BIN_INT8:
    return from_d((int8_t)bits);
  case BIN_UINT8:
  case BIN_UINT8_CLAMPED:
  case BIN_UINT16:
  case BIN_UINT32:
    return from_d((double)bits);
  case BIN_INT16:
    return from_d((int16_t)bits);
  case BIN_INT32:
    return from_d((int32_t)bits);
  case BIN_FLOAT16:
    return from_d(read_half((uint16_t)bits));
  case BIN_FLOAT32: {
    uint32_t narrow = (uint32_t)bits;
    float f;
    memcpy(&f, &narrow, sizeof f);
    return from_d(f);
  }
  case BIN_FLOAT64: {
    double d;
    memcpy(&d, &bits, sizeof d);
    // Buffer contents can encode any NaN payload, including our value tags.
    return from_d(d);
  }
  default:
    abort();
  }
}

static uint64_t binary_encode(tselement_type type, tsv value) {
  if (binary_bigint_type(type))
    return binary_encode_bigint(value);
  double number = to_d(value);
  switch (type) {
  case BIN_UINT8_CLAMPED:
    return binary_round_even(fmin(fmax(number, 0), 255));
  case BIN_FLOAT16:
    return write_half(number);
  case BIN_FLOAT32: {
    float f = (float)number;
    uint32_t bits;
    memcpy(&bits, &f, sizeof bits);
    return bits;
  }
  case BIN_FLOAT64: {
    uint64_t bits;
    memcpy(&bits, &number, sizeof bits);
    return bits;
  }
  default:
    return (uint32_t)to_int32(number);
  }
}

static uint8_t *typed_array_address(tsview *view, uint64_t index) {
  return view_buffer(view)->bytes + view->offset +
         (index << binary_elements[view->type].shift);
}

// Constant-width copies lower to unaligned native loads and stores.
static uint64_t typed_array_load_bits(tsview *view, uint64_t index) {
  const uint8_t *address = typed_array_address(view, index);
  switch (binary_element_size(view->type)) {
  case 1:
    return *address;
  case 2: {
    uint16_t value;
    memcpy(&value, address, sizeof value);
    return value;
  }
  case 4: {
    uint32_t value;
    memcpy(&value, address, sizeof value);
    return value;
  }
  case 8: {
    uint64_t value;
    memcpy(&value, address, sizeof value);
    return value;
  }
  default:
    abort();
  }
}

RT_INLINE tsv typed_array_read(tsview *view, uint64_t index) {
  return binary_decode(view->type, typed_array_load_bits(view, index));
}

static tsv typed_array_get(tsview *view, uint64_t index) {
  return index < typed_array_length(view) ? typed_array_read(view, index)
                                          : TSV_UNDEFINED;
}

static void typed_array_store(tsview *view, uint64_t index, tsv numeric) {
  uint8_t *address = typed_array_address(view, index);
  uint64_t value = binary_encode(view->type, numeric);
  switch (binary_element_size(view->type)) {
  case 1:
    *address = (uint8_t)value;
    return;
  case 2: {
    uint16_t halfword = (uint16_t)value;
    memcpy(address, &halfword, sizeof halfword);
    return;
  }
  case 4: {
    uint32_t word = (uint32_t)value;
    memcpy(address, &word, sizeof word);
    return;
  }
  case 8:
    memcpy(address, &value, sizeof value);
    return;
  default:
    abort();
  }
}

static bool typed_array_write(tsview *view, double index, tsv value) {
  tsv numeric = binary_convert(view->type, value);
  if (numeric == TSV_EXCEPTION)
    return false;
  if (binary_valid_index(view, index))
    typed_array_store(view, (uint64_t)index, numeric);
  return true;
}

static tsv binary_box(tsobject *object, tsv proto, tsheapkind kind) {
  *object =
      (tsobject){.header = {0, 0, kind}, .properties = {.prototype = proto}};
  tsv value = (uintptr_t)object;
#if !TSV_USE_JSC
  value |= TSV_NANBOX_OBJECT;
#endif
  return value;
}

static tsv binary_wrap_buffer(tsv proto, uint8_t *bytes, uint64_t length,
                              uint64_t maximum, bool shared, bool variable,
                              bool external) {
  tsbuffer *buffer = heap_alloc(sizeof *buffer);
  tsv value = binary_box(&buffer->object, proto, TSV_HEAP_BUFFER);
  buffer->bytes = bytes;
  buffer->length = length;
  buffer->maximum = maximum;
  buffer->shared = shared;
  buffer->variable = variable;
  buffer->detached = false;
  buffer->external = external;
  return value;
}

static tsv binary_new_buffer(tsv proto, uint64_t length, uint64_t maximum,
                             bool shared, bool variable) {
  // Reserve only the current logical size. Any newly exposed bytes are zeroed.
  uint8_t *bytes = calloc(length ? length : 1, 1);
  if (!bytes)
    return binary_range_error("Array buffer allocation failed");
  return binary_wrap_buffer(proto, bytes, length, maximum, shared, variable,
                            false);
}

static tsv binary_new_view(tsv proto, tsheapkind kind, tsv buffer,
                           uint64_t offset, uint64_t length,
                           tselement_type type) {
  tsview *view = heap_alloc(sizeof *view);
  tsv value = binary_box(&view->object, proto, kind);
  view->buffer = buffer;
  view->offset = offset;
  view->length = length;
  view->type = type;
  return value;
}

static tsv binary_prototype(tsv self, tsv new_target) {
  tsv proto = get_property(new_target, key_prototype());
  if (proto == TSV_EXCEPTION || is_object(proto))
    return proto;
  return get_property(self, key_prototype());
}

static tsv array_buffer_proto, shared_buffer_proto, data_view_proto,
    typed_array_proto, typed_array_constructor;
static tsv binary_array_prototypes[BIN_TYPE_COUNT];
static tsv binary_array_constructors[BIN_TYPE_COUNT];

#define BINARY_NATIVE(name)                                                    \
  static tsv name(tsv self __attribute__((unused)),                            \
                  tsv receiver __attribute__((unused)),                        \
                  const tsv *args __attribute__((unused)),                     \
                  uint64_t n __attribute__((unused)),                          \
                  tsv new_target __attribute__((unused)))

#define REQUIRE_NEW(name)                                                      \
  BINARY_NATIVE(call_##name) {                                                 \
    return binary_type_error("Constructor " #name " requires 'new'");          \
  }

REQUIRE_NEW(ArrayBuffer)
REQUIRE_NEW(SharedArrayBuffer)
REQUIRE_NEW(DataView)

static tsv buffer_construct_common(tsv self, const tsv *args, uint64_t n,
                                   tsv new_target, bool shared) {
  uint64_t length, maximum;
  const char *message = "Invalid array buffer length";
  if (!binary_index(array_argument(args, n, 0), &length, message))
    return TSV_EXCEPTION;
  tsv options = array_argument(args, n, 1);
  tsv max = is_object(options) ? get_property(options, ascii("maxByteLength"))
                               : TSV_UNDEFINED;
  bool variable = max != TSV_UNDEFINED;
  maximum = length;
  if (variable &&
      !binary_index(max, &maximum, "Invalid array buffer max length"))
    return TSV_EXCEPTION;
  if (length > maximum)
    return binary_range_error("Invalid array buffer max length");
  tsv proto = binary_prototype(self, new_target);
  return proto == TSV_EXCEPTION
             ? proto
             : binary_new_buffer(proto, length, maximum, shared, variable);
}

BINARY_NATIVE(array_buffer_construct) {
  return buffer_construct_common(self, args, n, new_target, false);
}

BINARY_NATIVE(shared_buffer_construct) {
  return buffer_construct_common(self, args, n, new_target, true);
}

BINARY_NATIVE(data_view_construct) {
  tsv buffer_value = array_argument(args, n, 0);
  if (!binary_brand(buffer_value, TSV_HEAP_BUFFER))
    return binary_type_error(
        "First argument to DataView constructor must be an ArrayBuffer");
  tsbuffer *buffer = (tsbuffer *)as_object(buffer_value);
  double start;
  if (!numeric_value(array_argument(args, n, 1), &start))
    return TSV_EXCEPTION;
  start = binary_integer(start);
  const char *detached =
      "Cannot perform DataView constructor on a detached ArrayBuffer";
  const char *offset_suffix = " is outside the bounds of the buffer";
  if (!binary_index_valid(start))
    return binary_range_value("Start offset ", from_d(start), offset_suffix);
  if (buffer->detached)
    return binary_type_error(detached);
  uint64_t offset = (uint64_t)start;
  uint64_t initial_length = buffer->length;
  if (offset > initial_length)
    return binary_range_value("Start offset ", from_d(start), offset_suffix);
  tsv length_arg = array_argument(args, n, 2);
  uint64_t length = buffer->variable ? UINT64_MAX : initial_length - offset;
  if (length_arg != TSV_UNDEFINED) {
    double size;
    if (!numeric_value(length_arg, &size))
      return TSV_EXCEPTION;
    size = binary_integer(size);
    if (!binary_index_valid(size) || size > (double)(initial_length - offset))
      return binary_range_value("Invalid DataView length ", from_d(size), NULL);
    length = (uint64_t)size;
  }
  tsv proto = binary_prototype(self, new_target);
  if (proto == TSV_EXCEPTION)
    return proto;
  if (buffer->detached)
    return binary_type_error(detached);
  if (offset > buffer->length)
    return binary_range_value("Start offset ", from_d(start), offset_suffix);
  if (length != UINT64_MAX && length > buffer->length - offset)
    return binary_range_value("Invalid DataView length ",
                              from_d((double)length), NULL);
  return binary_new_view(proto, TSV_HEAP_DATA_VIEW, buffer_value, offset,
                         length, BIN_UINT8);
}

static tsv typed_array_allocate(tsv proto, tselement_type type,
                                uint64_t count) {
  uint64_t size = binary_element_size(type);
  if (count > MAX_SAFE_LENGTH / size)
    return binary_range_error("Invalid typed array length");
  uint64_t length = count * size;
  tsv buffer =
      binary_new_buffer(array_buffer_proto, length, length, false, false);
  return buffer == TSV_EXCEPTION ? buffer
                                 : binary_new_view(proto, TSV_HEAP_TYPED_ARRAY,
                                                   buffer, 0, length, type);
}

static tsv typed_array_over_buffer(tsv proto, tselement_type type, tsv value,
                                   tsv offset_arg, tsv length_arg) {
  tsbuffer *buffer = (tsbuffer *)as_object(value);
  unsigned size = binary_element_size(type);
  const char *name = binary_elements[type].name;
  double start;
  if (!numeric_value(offset_arg, &start))
    return TSV_EXCEPTION;
  start = binary_integer(start);
  const char *offset_suffix = " is outside the bounds of the buffer";
  if (!binary_index_valid(start))
    return binary_range_value("Start offset ", offset_arg, offset_suffix);
  uint64_t offset = (uint64_t)start;
  if (offset % size) {
    char message[112];
    snprintf(message, sizeof message,
             "start offset of %s should be a multiple of %u", name, size);
    return binary_range_error(message);
  }
  uint64_t count = 0;
  if (length_arg != TSV_UNDEFINED) {
    double length;
    if (!numeric_value(length_arg, &length))
      return TSV_EXCEPTION;
    length = binary_integer(length);
    if (!binary_index_valid(length))
      return binary_range_value("Invalid typed array length: ", length_arg,
                                NULL);
    count = (uint64_t)length;
  }
  if (buffer->detached) {
    return binary_type_error(
        "Cannot perform Construct on a detached ArrayBuffer");
  }
  if (offset > buffer->length)
    return binary_range_value("Start offset ", offset_arg, offset_suffix);
  uint64_t available = buffer->length - offset;
  uint64_t length;
  if (length_arg != TSV_UNDEFINED) {
    if (count > available / size)
      return binary_range_value("Invalid typed array length: ", length_arg,
                                NULL);
    length = count * size;
  } else if (buffer->variable) {
    length = UINT64_MAX;
  } else {
    if (available % size) {
      char message[112];
      snprintf(message, sizeof message,
               "byte length of %s should be a multiple of %u", name, size);
      return binary_range_error(message);
    }
    length = available;
  }
  return binary_new_view(proto, TSV_HEAP_TYPED_ARRAY, value, offset, length,
                         type);
}

static tsv binary_collect(tsv source, tsv method) {
  tsiterator_record iterator;
  if (!iterator_from_method(&iterator, source, method))
    return TSV_EXCEPTION;
  tsv list = fresh_array(0);
  for (;;) {
    tsv value = iterator_step(&iterator, true);
    if (value == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    if (iterator.done)
      return list;
    if (tsllvm_rt_array_append(list, value) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
}

static tsv typed_array_from_object(tsv proto, tselement_type type, tsv source) {
  uint64_t length;
  if (binary_brand(source, TSV_HEAP_TYPED_ARRAY)) {
    tsview *from = (tsview *)as_object(source);
    if (!typed_array_validate(source, &length, "constructor") ||
        !binary_same_content(type, from->type))
      return TSV_EXCEPTION;
    tsv result = typed_array_allocate(proto, type, length);
    if (result == TSV_EXCEPTION)
      return result;
    tsview *to = (tsview *)as_object(result);
    if (type == from->type && length)
      memcpy(typed_array_address(to, 0), typed_array_address(from, 0),
             length * binary_element_size(type));
    else
      for (uint64_t i = 0; i < length; i++)
        typed_array_store(to, i, typed_array_read(from, i));
    return result;
  }
  tsv method = get_property(source, well_known_iterator());
  if (method == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  if (!nullish(method)) {
    if (!is_function(method))
      return binary_type_error("Found non-callable @@iterator");
    source = binary_collect(source, method);
    if (source == TSV_EXCEPTION)
      return source;
  }
  if (!array_length_of(source, &length, NULL))
    return TSV_EXCEPTION;
  tsv result = typed_array_allocate(proto, type, length);
  if (result == TSV_EXCEPTION)
    return result;
  for (uint64_t i = 0; i < length; i++)
    if (!typed_array_write((tsview *)as_object(result), (double)i,
                           indexed_get(source, i, false)))
      return TSV_EXCEPTION;
  return result;
}

static tsv typed_array_construct(tsv self, const tsv *args, uint64_t n,
                                 tsv new_target, tselement_type type) {
  tsv input = array_argument(args, n, 0);
  if (!is_object(input)) {
    double requested;
    if (!numeric_value(input, &requested))
      return TSV_EXCEPTION;
    double size = binary_integer(requested);
    if (!binary_index_valid(size))
      return binary_range_value("Invalid typed array length: ", input, NULL);
    uint64_t count = (uint64_t)size;
    tsv proto = binary_prototype(self, new_target);
    return proto == TSV_EXCEPTION ? proto
                                  : typed_array_allocate(proto, type, count);
  }
  tsv proto = binary_prototype(self, new_target);
  if (proto == TSV_EXCEPTION)
    return proto;
  if (binary_brand(input, TSV_HEAP_BUFFER))
    return typed_array_over_buffer(proto, type, input,
                                   array_argument(args, n, 1),
                                   array_argument(args, n, 2));
  return typed_array_from_object(proto, type, input);
}

#define TYPED_CONSTRUCTOR(name, kind)                                          \
  REQUIRE_NEW(name)                                                            \
  BINARY_NATIVE(construct_##name) {                                            \
    return typed_array_construct(self, args, n, new_target, kind);             \
  }
TYPED_CONSTRUCTOR(Int8Array, BIN_INT8)
TYPED_CONSTRUCTOR(Uint8Array, BIN_UINT8)
TYPED_CONSTRUCTOR(Uint8ClampedArray, BIN_UINT8_CLAMPED)
TYPED_CONSTRUCTOR(Int16Array, BIN_INT16)
TYPED_CONSTRUCTOR(Uint16Array, BIN_UINT16)
TYPED_CONSTRUCTOR(Int32Array, BIN_INT32)
TYPED_CONSTRUCTOR(Uint32Array, BIN_UINT32)
TYPED_CONSTRUCTOR(Float16Array, BIN_FLOAT16)
TYPED_CONSTRUCTOR(Float32Array, BIN_FLOAT32)
TYPED_CONSTRUCTOR(Float64Array, BIN_FLOAT64)
TYPED_CONSTRUCTOR(BigInt64Array, BIN_BIGINT64)
TYPED_CONSTRUCTOR(BigUint64Array, BIN_BIGUINT64)
#undef TYPED_CONSTRUCTOR
#undef REQUIRE_NEW

static bool buffer_receiver(tsv receiver, bool shared, const char *method) {
  if (binary_brand(receiver, TSV_HEAP_BUFFER) &&
      ((tsbuffer *)as_object(receiver))->shared == shared)
    return true;
  PROPERTY_ERROR(ascii("Method "), ascii(method),
                 ascii(" called on incompatible receiver "),
                 diagnostic_value(receiver));
  return false;
}

static tsv buffer_detached_error(const char *method) {
  return PROPERTY_ERROR(ascii("Cannot perform "), ascii(method),
                        ascii(" on a detached ArrayBuffer"));
}

static tsv view_invalid_error(const char *method) {
  return PROPERTY_ERROR(ascii("Cannot perform "), ascii(method),
                        ascii(" on a detached or out-of-bounds ArrayBuffer"));
}

static bool binary_resize(tsbuffer *buffer, uint64_t length) {
  if (length == buffer->length)
    return true;
  uint8_t *bytes = realloc(buffer->bytes, length ? length : 1);
  if (!bytes) {
    binary_range_error("Array buffer allocation failed");
    return false;
  }
  if (length > buffer->length)
    memset(bytes + buffer->length, 0, length - buffer->length);
  buffer->bytes = bytes;
  buffer->length = length;
  return true;
}

static tsv buffer_resize(tsv receiver, tsv size, bool shared) {
  const char *method = shared ? "SharedArrayBuffer.prototype.grow"
                              : "ArrayBuffer.prototype.resize";
  if (!buffer_receiver(receiver, shared, method))
    return TSV_EXCEPTION;
  tsbuffer *buffer = (tsbuffer *)as_object(receiver);
  if (!buffer->variable)
    return PROPERTY_ERROR(
        ascii("Method "), ascii(method),
        ascii(" called on incompatible receiver "),
        ascii(shared ? "#<SharedArrayBuffer>" : "#<ArrayBuffer>"));
  const char *message =
      shared ? "SharedArrayBuffer.prototype.grow: Invalid length parameter"
             : "ArrayBuffer.prototype.resize: Invalid length parameter";
  uint64_t length;
  if (!binary_index(size, &length, message))
    return TSV_EXCEPTION;
  if (buffer->detached)
    return buffer_detached_error(method);
  if (length > buffer->maximum || (shared && length < buffer->length))
    return binary_range_error(message);
  return binary_resize(buffer, length) ? TSV_UNDEFINED : TSV_EXCEPTION;
}

BINARY_NATIVE(array_buffer_resize) {
  return buffer_resize(receiver, array_argument(args, n, 0), false);
}

BINARY_NATIVE(shared_buffer_grow) {
  return buffer_resize(receiver, array_argument(args, n, 0), true);
}

static void detach_buffer(tsbuffer *buffer) {
  buffer->bytes = NULL;
  buffer->length = 0;
  buffer->detached = true;
}

static tsv buffer_transfer(tsv receiver, tsv size, bool fixed) {
  const char *method = fixed ? "ArrayBuffer.prototype.transferToFixedLength"
                             : "ArrayBuffer.prototype.transfer";
  if (!buffer_receiver(receiver, false, method))
    return TSV_EXCEPTION;
  tsbuffer *source = (tsbuffer *)as_object(receiver);
  uint64_t length = source->length;
  if (size != TSV_UNDEFINED &&
      !binary_index(size, &length, "Invalid array buffer length"))
    return TSV_EXCEPTION;
  if (source->detached)
    return buffer_detached_error(method);
  bool variable = !fixed && source->variable;
  uint64_t maximum = variable ? source->maximum : length;
  if (length > maximum)
    return binary_range_error("Invalid array buffer length");
  tsv result;
  if (source->external && length != source->length) {
    result =
        binary_new_buffer(array_buffer_proto, length, maximum, false, variable);
    if (result == TSV_EXCEPTION)
      return result;
    uint64_t copy = length < source->length ? length : source->length;
    if (copy)
      memcpy(((tsbuffer *)as_object(result))->bytes, source->bytes, copy);
  } else {
    if (!binary_resize(source, length))
      return TSV_EXCEPTION;
    result = binary_wrap_buffer(array_buffer_proto, source->bytes, length,
                                maximum, false, variable, source->external);
  }
  detach_buffer(source);
  return result;
}

BINARY_NATIVE(array_buffer_transfer) {
  return buffer_transfer(receiver, array_argument(args, n, 0), false);
}

BINARY_NATIVE(array_buffer_transfer_fixed) {
  return buffer_transfer(receiver, array_argument(args, n, 0), true);
}

static tsv binary_species(tsv value, tsv fallback) {
  tsv ctor = get_property(value, key_constructor());
  if (ctor == TSV_UNDEFINED)
    return fallback;
  if (ctor == TSV_EXCEPTION)
    return ctor;
  if (!is_object(ctor))
    return binary_type_error("The .constructor property is not an object");
  tsv species = get_property(ctor, well_known_species());
  if (nullish(species))
    return fallback;
  if (species == TSV_EXCEPTION)
    return species;
  return is_constructor(species)
             ? species
             : binary_type_error(
                   "object.constructor[Symbol.species] is not a constructor");
}

BINARY_NATIVE(binary_species_get) { return receiver; }

static tsv binary_buffer_constructors[2];

static tsv buffer_slice(tsv receiver, const tsv *args, uint64_t n,
                        bool shared) {
  const char *method = shared ? "SharedArrayBuffer.prototype.slice"
                              : "ArrayBuffer.prototype.slice";
  if (!buffer_receiver(receiver, shared, method))
    return TSV_EXCEPTION;
  tsbuffer *source = (tsbuffer *)as_object(receiver);
  if (source->detached)
    return buffer_detached_error(method);
  uint64_t length = source->length, start, end = length;
  if (!array_position(array_argument(args, n, 0), length, &start) ||
      (array_argument(args, n, 1) != TSV_UNDEFINED &&
       !array_position(args[1], length, &end)))
    return TSV_EXCEPTION;
  uint64_t count = end > start ? end - start : 0;
  tsv ctor = binary_species(receiver, binary_buffer_constructors[shared]);
  if (ctor == TSV_EXCEPTION)
    return ctor;
  tsv size = from_d((double)count);
  tsv result = construct(ctor, ctor, &size, 1);
  if (result == TSV_EXCEPTION)
    return result;
  if (!buffer_receiver(result, shared, method))
    return TSV_EXCEPTION;
  tsbuffer *target = (tsbuffer *)as_object(result);
  if (target->detached)
    return buffer_detached_error(method);
  if (source == target)
    return PROPERTY_ERROR(
        ascii("Method "), ascii(method),
        ascii(" called on incompatible receiver "),
        ascii(shared ? "#<SharedArrayBuffer>" : "#<ArrayBuffer>"));
  if (target->length < count)
    return binary_type_error(shared ? "Derived SharedArrayBuffer constructor "
                                      "created a buffer which was too small"
                                    : "Derived ArrayBuffer constructor created "
                                      "a buffer which was too small");
  if (source->detached)
    return buffer_detached_error(method);
  if (start < source->length && count) {
    uint64_t available = source->length - start;
    memcpy(target->bytes, source->bytes + start,
           count < available ? count : available);
  }
  return result;
}

BINARY_NATIVE(array_buffer_slice) {
  return buffer_slice(receiver, args, n, false);
}
BINARY_NATIVE(shared_buffer_slice) {
  return buffer_slice(receiver, args, n, true);
}

#define BUFFER_GETTER(entry, owner, property, shared, expression)              \
  BINARY_NATIVE(entry) {                                                       \
    if (!buffer_receiver(receiver, shared,                                     \
                         "get " #owner ".prototype." #property))               \
      return TSV_EXCEPTION;                                                    \
    tsbuffer *buffer = (tsbuffer *)as_object(receiver);                        \
    return (expression);                                                       \
  }
BUFFER_GETTER(ab_byte_length, ArrayBuffer, byteLength, false,
              from_d((double)buffer->length))
BUFFER_GETTER(sab_byte_length, SharedArrayBuffer, byteLength, true,
              from_d((double)buffer->length))
BUFFER_GETTER(ab_max_length, ArrayBuffer, maxByteLength, false,
              from_d(buffer->detached ? 0 : (double)buffer->maximum))
BUFFER_GETTER(sab_max_length, SharedArrayBuffer, maxByteLength, true,
              from_d((double)buffer->maximum))
BUFFER_GETTER(ab_resizable, ArrayBuffer, resizable, false,
              from_bool(buffer->variable))
BUFFER_GETTER(sab_growable, SharedArrayBuffer, growable, true,
              from_bool(buffer->variable))
BUFFER_GETTER(ab_detached, ArrayBuffer, detached, false,
              from_bool(buffer->detached))
#undef BUFFER_GETTER

BINARY_NATIVE(array_buffer_is_view) {
  tsv value = array_argument(args, n, 0);
  return from_bool(binary_brand(value, TSV_HEAP_TYPED_ARRAY) ||
                   binary_brand(value, TSV_HEAP_DATA_VIEW));
}

static tsv data_view_access(tsv receiver, const tsv *args, uint64_t n,
                            tselement_type type, bool write,
                            const char *method) {
  if (!binary_brand(receiver, TSV_HEAP_DATA_VIEW))
    return PROPERTY_ERROR(ascii("Method "), ascii(method),
                          ascii(" called on incompatible receiver "),
                          diagnostic_value(receiver));
  const char *range = "Offset is outside the bounds of the DataView";
  uint64_t offset;
  if (!binary_index(array_argument(args, n, 0), &offset, range))
    return TSV_EXCEPTION;
  tsv value = TSV_UNDEFINED;
  if (write) {
    value = binary_convert(type, array_argument(args, n, 1));
    if (value == TSV_EXCEPTION)
      return value;
  }
  bool little = truthy(array_argument(args, n, write ? 2 : 1));
  tsview *view = (tsview *)as_object(receiver);
  uint64_t length;
  if (!view_byte_length(view, &length))
    return view_invalid_error(method);
  unsigned size = binary_element_size(type);
  if (offset > length || size > length - offset)
    return binary_range_error(range);
  uint8_t *bytes = view_buffer(view)->bytes + view->offset + offset;
  if (!write)
    return binary_decode(type, binary_load(bytes, size, little));
  binary_store(bytes, size, little, binary_encode(type, value));
  return TSV_UNDEFINED;
}

#define VIEW_ACCESS(name, type)                                                \
  BINARY_NATIVE(dv_get_##name) {                                               \
    return data_view_access(receiver, args, n, type, false,                    \
                            "DataView.prototype.get" #name);                   \
  }                                                                            \
  BINARY_NATIVE(dv_set_##name) {                                               \
    return data_view_access(receiver, args, n, type, true,                     \
                            "DataView.prototype.set" #name);                   \
  }
VIEW_ACCESS(Int8, BIN_INT8)
VIEW_ACCESS(Uint8, BIN_UINT8)
VIEW_ACCESS(Int16, BIN_INT16)
VIEW_ACCESS(Uint16, BIN_UINT16)
VIEW_ACCESS(Int32, BIN_INT32)
VIEW_ACCESS(Uint32, BIN_UINT32)
VIEW_ACCESS(Float16, BIN_FLOAT16)
VIEW_ACCESS(Float32, BIN_FLOAT32)
VIEW_ACCESS(Float64, BIN_FLOAT64)
VIEW_ACCESS(BigInt64, BIN_BIGINT64)
VIEW_ACCESS(BigUint64, BIN_BIGUINT64)
#undef VIEW_ACCESS

static tsv binary_view_property(tsv receiver, tsheapkind kind,
                                unsigned property, const char *method) {
  if (!binary_brand(receiver, kind))
    return PROPERTY_ERROR(ascii("Method "), ascii(method),
                          ascii(" called on incompatible receiver "),
                          diagnostic_value(receiver));
  tsview *view = (tsview *)as_object(receiver);
  if (property == 0)
    return view->buffer;
  uint64_t length;
  if (!view_byte_length(view, &length))
    return kind == TSV_HEAP_TYPED_ARRAY ? from_d(0)
                                        : view_invalid_error(method);
  if (property == 2)
    return from_d((double)view->offset);
  if (kind == TSV_HEAP_TYPED_ARRAY)
    length -= length % binary_element_size(view->type);
  return from_d((double)length);
}

#define VIEW_GETTER(entry, brand, owner, key, property)                        \
  BINARY_NATIVE(entry) {                                                       \
    return binary_view_property(receiver, brand, property,                     \
                                "get " owner ".prototype." #key);              \
  }
VIEW_GETTER(dv_buffer, TSV_HEAP_DATA_VIEW, "DataView", buffer, 0)
VIEW_GETTER(dv_byte_length, TSV_HEAP_DATA_VIEW, "DataView", byteLength, 1)
VIEW_GETTER(dv_byte_offset, TSV_HEAP_DATA_VIEW, "DataView", byteOffset, 2)
VIEW_GETTER(ta_buffer, TSV_HEAP_TYPED_ARRAY, "TypedArray", buffer, 0)
VIEW_GETTER(ta_byte_length, TSV_HEAP_TYPED_ARRAY, "TypedArray", byteLength, 1)
VIEW_GETTER(ta_byte_offset, TSV_HEAP_TYPED_ARRAY, "TypedArray", byteOffset, 2)
#undef VIEW_GETTER

BINARY_NATIVE(ta_length) {
  if (!binary_brand(receiver, TSV_HEAP_TYPED_ARRAY))
    return PROPERTY_ERROR(ascii("Method get TypedArray.prototype.length called "
                                "on incompatible receiver "),
                          diagnostic_value(receiver));
  return from_d((double)typed_array_length((tsview *)as_object(receiver)));
}

BINARY_NATIVE(ta_tag) {
  if (!binary_brand(receiver, TSV_HEAP_TYPED_ARRAY))
    return TSV_UNDEFINED;
  return from_str(
      ascii(binary_elements[((tsview *)as_object(receiver))->type].name));
}

static tsv typed_array_iterator(tsv value, tsiteration kind, const char *name) {
  uint64_t length;
  if (!typed_array_validate(value, &length, name))
    return TSV_EXCEPTION;
  init_iterator_intrinsics();
  return native_iterator(value, 0, kind);
}

BINARY_NATIVE(ta_values) {
  return typed_array_iterator(receiver, ITER_ARRAY_VALUE, "values");
}
BINARY_NATIVE(ta_keys) {
  return typed_array_iterator(receiver, ITER_ARRAY_KEY, "keys");
}
BINARY_NATIVE(ta_entries) {
  return typed_array_iterator(receiver, ITER_ARRAY_ENTRY, "entries");
}

// The compiler borrows these bytes only within a region that cannot reenter
// JavaScript, resize the buffer, or detach it.
uint8_t *tsllvm_rt_f64_span(tsv receiver, tsv initial, uint64_t count) {
  if (!count || !is_num(initial) ||
      !binary_brand(receiver, TSV_HEAP_TYPED_ARRAY))
    return NULL;
  tsview *view = (tsview *)as_object(receiver);
  if (view->type != BIN_FLOAT64 || typed_array_length(view) < count)
    return NULL;
  return typed_array_address(view, 0);
}

#include "tsllvm_typed_array_methods.c"
#include "tsllvm_uint8_codec.c"
#undef BINARY_NATIVE
