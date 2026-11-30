// Native entries for the node:ffi memory APIs. These share the JS value and
// binary-storage representations used by the rest of the runtime.
static RT_COLD tsv ffi_error(const char *kind, const char *code,
                             const char *message) {
  tsllvm_rt_throw_error(kind, strlen(kind), message, strlen(message));
  tsv error = tsllvm_rt_take_exception();
  define(as_object(error), ascii("code"), from_str(ascii(code)), DATA_PROPERTY);
  tsllvm_rt_raise(error);
  return TSV_EXCEPTION;
}

static RT_COLD tsv ffi_bad_type(const char *message) {
  return ffi_error("TypeError", "ERR_INVALID_ARG_TYPE", message);
}

static RT_COLD tsv ffi_bad_value(const char *message) {
  return ffi_error("TypeError", "ERR_INVALID_ARG_VALUE", message);
}

static tsv ffi_box_uint64(uint64_t value) {
  uint32_t limbs[] = {(uint32_t)value, (uint32_t)(value >> 32)};
  return big_box(limbs, 2, false);
}

static uint64_t ffi_bigint_magnitude(bigview value) {
  return ((uint64_t)big_digit(value, 1) << 32) | big_digit(value, 0);
}

static bool ffi_labeled_address(tsv value, uintptr_t *address,
                                const char *label) {
  char message[96];
  if (!is_bigint(value)) {
    snprintf(message, sizeof message, "The %s must be a bigint", label);
    ffi_bad_type(message);
    return false;
  }
  uint32_t scratch[2];
  bigview integer = bigint_view(value, scratch);
  if (integer.negative || integer.count > 2) {
    snprintf(message, sizeof message, "The %s must be a non-negative bigint",
             label);
    ffi_bad_value(message);
    return false;
  }
  uint64_t bits = ffi_bigint_magnitude(integer);
  if (bits > UINTPTR_MAX) {
    snprintf(message, sizeof message,
             "The %s exceeds the platform pointer range", label);
    ffi_bad_value(message);
    return false;
  }
  *address = (uintptr_t)bits;
  return true;
}

static bool ffi_address(tsv value, uintptr_t *address) {
  return ffi_labeled_address(value, address, "pointer");
}

#define FFI_MAX_SAFE_INTEGER INT64_C(9007199254740991)

static bool ffi_size(tsv value, size_t *size, const char *label) {
  char message[96];
  if (!is_num(value)) {
    snprintf(message, sizeof message, "The %s must be a number", label);
    ffi_bad_type(message);
    return false;
  }
  double number = to_d(value);
  if (!isfinite(number) || number < 0 || trunc(number) != number) {
    snprintf(message, sizeof message, "The %s must be a non-negative integer",
             label);
    ffi_bad_value(message);
    return false;
  }
  if (number > FFI_MAX_SAFE_INTEGER || number > (double)SIZE_MAX) {
    snprintf(message, sizeof message, "The %s is too large", label);
    ffi_error("RangeError", "ERR_OUT_OF_RANGE", message);
    return false;
  }
  *size = (size_t)number;
  return true;
}

static void *ffi_memory_address(const tsv *args, uint64_t count, size_t width,
                                bool write) {
  uintptr_t address;
  if (!ffi_address(tsllvm_rt_arg(args, count, 0), &address))
    return NULL;
  if (!address) {
    ffi_error("Error", "ERR_FFI_INVALID_POINTER",
              "Cannot dereference a null pointer");
    return NULL;
  }
  tsv offset_value = tsllvm_rt_arg(args, count, 1);
  size_t offset = 0;
  if (offset_value != TSV_UNDEFINED) {
    if (!ffi_size(offset_value, &offset, "offset"))
      return NULL;
  } else if (write) {
    ffi_bad_value("Expected an offset argument");
    return NULL;
  }
  if (offset > UINTPTR_MAX - address) {
    ffi_bad_value("The pointer and offset exceed the platform address range");
    return NULL;
  }
  address += offset;
  if (write && tsllvm_rt_arg(args, count, 2) == TSV_UNDEFINED) {
    ffi_bad_value("Expected a value argument");
    return NULL;
  }
  if (width - 1 > UINTPTR_MAX - address) {
    ffi_bad_value("The accessed range exceeds the platform address range");
    return NULL;
  }
  return (void *)address;
}

static bool ffi_number_in_range(tsv value, double min, double max) {
  if (!is_num(value))
    return false;
  double number = to_d(value);
  return isfinite(number) && min <= number && number <= max &&
         trunc(number) == number;
}

static bool ffi_integer64(tsv value, bool sign, uint64_t *bits) {
  if (is_bigint(value)) {
    uint32_t scratch[2];
    bigview integer = bigint_view(value, scratch);
    uint64_t magnitude = ffi_bigint_magnitude(integer);
    if (integer.count > 2 ||
        (sign ? magnitude > (uint64_t)INT64_MAX + integer.negative
              : integer.negative)) {
      ffi_bad_value(sign ? "Value must be an int64" : "Value must be a uint64");
      return false;
    }
    *bits = integer.negative ? -magnitude : magnitude;
    return true;
  }
  if (!is_num(value)) {
    ffi_bad_value("Value must be a bigint or a number");
    return false;
  }
  int64_t min = sign ? -FFI_MAX_SAFE_INTEGER : 0;
  if (!ffi_number_in_range(value, min, FFI_MAX_SAFE_INTEGER)) {
    ffi_bad_value(sign ? "Value must be an int64" : "Value must be a uint64");
    return false;
  }
  *bits = (uint64_t)(int64_t)to_d(value);
  return true;
}

#define FFI_ENTRY(name)                                                        \
  static tsv ffi_##name(tsv self __attribute__((unused)),                      \
                        tsv receiver __attribute__((unused)), const tsv *args, \
                        uint64_t count, NATIVE_NEW_TARGET)

#define FFI_GETTER(name, type, box)                                            \
  FFI_ENTRY(get##name) {                                                       \
    type number;                                                               \
    const void *address =                                                      \
        ffi_memory_address(args, count, sizeof number, false);                 \
    if (!address)                                                              \
      return TSV_EXCEPTION;                                                    \
    memcpy(&number, address, sizeof number);                                   \
    return box(number);                                                        \
  }

#define FFI_SETTER(name, type, check, message)                                 \
  FFI_ENTRY(set##name) {                                                       \
    type number;                                                               \
    void *address = ffi_memory_address(args, count, sizeof number, true);      \
    if (!address)                                                              \
      return TSV_EXCEPTION;                                                    \
    tsv value = tsllvm_rt_arg(args, count, 2);                                 \
    if (!(check))                                                              \
      return ffi_bad_value(message);                                           \
    number = (type)to_d(value);                                                \
    memcpy(address, &number, sizeof number);                                   \
    return TSV_UNDEFINED;                                                      \
  }

#define FFI_SMALL_INTEGER(name, type, min, max, spelling)                      \
  FFI_GETTER(name, type, from_d)                                               \
  FFI_SETTER(name, type, ffi_number_in_range(value, min, max),                 \
             "Value must be " spelling)

#define FFI_INT64(name, type, sign, box)                                       \
  FFI_GETTER(name, type, box)                                                  \
  FFI_ENTRY(set##name) {                                                       \
    uint64_t bits;                                                             \
    void *address = ffi_memory_address(args, count, sizeof bits, true);        \
    if (!address ||                                                            \
        !ffi_integer64(tsllvm_rt_arg(args, count, 2), sign, &bits))            \
      return TSV_EXCEPTION;                                                    \
    memcpy(address, &bits, sizeof bits);                                       \
    return TSV_UNDEFINED;                                                      \
  }

#define FFI_FLOAT(name, type, spelling)                                        \
  FFI_GETTER(name, type, from_d)                                               \
  FFI_SETTER(name, type, is_num(value), "Value must be a " spelling)

#define FFI_MEMORY_TYPES                                                       \
  FFI_SMALL_INTEGER(Int8, int8_t, INT8_MIN, INT8_MAX, "an int8")               \
  FFI_SMALL_INTEGER(Uint8, uint8_t, 0, UINT8_MAX, "a uint8")                   \
  FFI_SMALL_INTEGER(Int16, int16_t, INT16_MIN, INT16_MAX, "an int16")          \
  FFI_SMALL_INTEGER(Uint16, uint16_t, 0, UINT16_MAX, "a uint16")               \
  FFI_SMALL_INTEGER(Int32, int32_t, INT32_MIN, INT32_MAX, "an int32")          \
  FFI_SMALL_INTEGER(Uint32, uint32_t, 0, UINT32_MAX, "a uint32")               \
  FFI_INT64(Int64, int64_t, true, big_from_i64)                                \
  FFI_INT64(Uint64, uint64_t, false, ffi_box_uint64)                           \
  FFI_FLOAT(Float32, float, "float")                                           \
  FFI_FLOAT(Float64, double, "double")

FFI_MEMORY_TYPES

#undef FFI_FLOAT
#undef FFI_INT64
#undef FFI_SMALL_INTEGER
#undef FFI_SETTER
#undef FFI_GETTER

static uintptr_t ffi_binary_address(tsbuffer *buffer, tsview *view) {
  if (!buffer->external && !buffer->variable && buffer->length == 0)
    return 0;
  uint64_t size;
  uint64_t offset = view && view_byte_length(view, &size) ? view->offset : 0;
  return (uintptr_t)buffer->bytes + offset;
}

FFI_ENTRY(getRawPointer) {
  tsv value = tsllvm_rt_arg(args, count, 0);
  tsbuffer *buffer;
  tsview *view = NULL;
  if (binary_brand(value, TSV_HEAP_BUFFER)) {
    buffer = (tsbuffer *)as_object(value);
  } else if (binary_brand(value, TSV_HEAP_TYPED_ARRAY) ||
             binary_brand(value, TSV_HEAP_DATA_VIEW)) {
    view = (tsview *)as_object(value);
    buffer = view_buffer(view);
  } else {
    return ffi_bad_type("The first argument must be a Buffer, ArrayBuffer, "
                        "SharedArrayBuffer, or ArrayBufferView");
  }
  if (buffer->detached)
    return ffi_bad_value(
        view ? "ArrayBufferView is backed by a detached ArrayBuffer"
             : "ArrayBuffer is detached");
  return ffi_box_uint64(ffi_binary_address(buffer, view));
}

#include "tsllvm_ffi_views.c"

#undef FFI_ENTRY
#undef FFI_MAX_SAFE_INTEGER

static void ffi_install_calls(tsv value);

static tsv ffi_type_constants(void) {
  tsv value = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsobject *types = as_object(value);
#define FFI_TYPE(name, constant, kind)                                         \
  define(types, ascii(#constant), from_str(ascii(name)), ENUMERABLE);
#define FFI_ALIAS(name, kind)
#include "tsllvm_ffi_types.def"
#undef FFI_ALIAS
#undef FFI_TYPE
  types->properties.nonextensible = true;
  return value;
}

static tsv load_node_ffi(void) {
  tsv value = tsllvm_rt_object_new();
  tsobject *object = as_object(value);
  ffi_install_calls(value);
  define(object, ascii("types"), ffi_type_constants(), DATA_PROPERTY);
#define FFI_INSTALL(name)                                                      \
  define(object, ascii(#name), native(ffi_##name, #name, 0), DATA_PROPERTY);
#define FFI_INSTALL_PAIR(name) FFI_INSTALL(get##name) FFI_INSTALL(set##name)
#define FFI_SMALL_INTEGER(name, ...) FFI_INSTALL_PAIR(name)
#define FFI_INT64(name, ...) FFI_INSTALL_PAIR(name)
#define FFI_FLOAT(name, ...) FFI_INSTALL_PAIR(name)
  FFI_MEMORY_TYPES
  FFI_INSTALL(getRawPointer)
  FFI_INSTALL(toArrayBuffer)
  FFI_INSTALL(toString)
#undef FFI_FLOAT
#undef FFI_INT64
#undef FFI_SMALL_INTEGER
#undef FFI_INSTALL_PAIR
#undef FFI_INSTALL
#undef FFI_MEMORY_TYPES
#if defined(__APPLE__)
  const char *suffix = "dylib";
#elif defined(_WIN32)
  const char *suffix = "dll";
#else
  const char *suffix = "so";
#endif
  define(object, ascii("suffix"), from_str(ascii(suffix)), DATA_PROPERTY);
  return value;
}
