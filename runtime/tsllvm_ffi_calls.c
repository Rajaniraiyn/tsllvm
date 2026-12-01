// The loader resolves addresses and maintains JS library state. A compiled
// wrapper converts arguments and issues the typed native call.
#include <dlfcn.h>
#include <inttypes.h>
#include <limits.h>

typedef struct tsffi_callback tsffi_callback;
typedef struct tsffi_resource tsffi_resource;

// The library owns this record until close or GC transfers it for release.
struct tsffi_resource {
  tsffi_resource *next;
  void (*release)(tsffi_resource *);
  void *handle;
  tsffi_callback *callbacks;
  bool closing;
};

typedef struct {
  tsobject object;
  tsffi_resource *resource;
  bool open;
  tsv path;
  tsv functions;
  tsv symbols;
} tsffi_library;

typedef struct {
  tsv library;
  tsv result;
  tsv functions;
  tsv symbols;
} tsffi_open;

static tsv ffi_closed(void) {
  return ffi_error("Error", "ERR_FFI_LIBRARY_CLOSED", "Library is closed");
}

static tsv ffi_loader_error(const char *operation, const char *reason) {
  size_t size = strlen(operation) + strlen(reason) + sizeof " failed: ";
  char *message = xrealloc(NULL, size);
  snprintf(message, size, "%s failed: %s", operation, reason);
  tsv error = ffi_error("Error", "ERR_FFI_CALL_FAILED", message);
  free(message);
  return error;
}

static char *ffi_c_string(tsstr *string, const char *label) {
  char *bytes = xrealloc(NULL, (size_t)string->len * 3 + 1);
  size_t length = encode_units(string->units, string->len, bytes, true);
  if (memchr(bytes, 0, length)) {
    char message[128];
    snprintf(message, sizeof message, "%s must not contain null bytes", label);
    ffi_bad_value(message);
    free(bytes);
    return NULL;
  }
  bytes[length] = 0;
  return bytes;
}

static tsffi_library *ffi_library(tsv value) {
  if (has_object_kind(value, TSV_HEAP_FFI_LIBRARY))
    return (tsffi_library *)as_object(value);
  type_error("Illegal invocation");
  return NULL;
}

static void ffi_destroy_callbacks(tsffi_callback *callbacks);
static void ffi_install_callback_methods(tsobject *proto);

static void ffi_release_resource(tsffi_resource *resource) {
  resource->closing = true;
  if (resource->handle)
    dlclose(resource->handle);
  ffi_destroy_callbacks(resource->callbacks);
  free(resource);
}

static tsffi_resource *ffi_library_resource(tsffi_library *library) {
  if (!library->resource) {
    tsffi_resource *resource = heap_alloc_external(sizeof *resource);
    *resource = (tsffi_resource){.release = ffi_release_resource};
    library->resource = resource;
  }
  return library->resource;
}

static void ffi_close_handle(tsffi_library *library) {
  tsffi_resource *resource = library->resource;
  library->resource = NULL;
  library->open = false;
  library->functions = TSV_UNDEFINED;
  library->symbols = TSV_UNDEFINED;
  if (resource)
    ffi_release_resource(resource);
}

#define FFI_METHOD(name)                                                       \
  static tsv ffi_##name(                                                       \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t count __attribute__((unused)), NATIVE_NEW_TARGET)

FFI_METHOD(close) {
  tsffi_library *library = ffi_library(receiver);
  if (!library)
    return TSV_EXCEPTION;
  ffi_close_handle(library);
  return TSV_UNDEFINED;
}

FFI_METHOD(path) {
  tsffi_library *library = ffi_library(receiver);
  return library ? library->path : TSV_EXCEPTION;
}

static tsv ffi_copy_properties(tsv source) {
  tsv result = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsobject *input = as_object(source);
  tsobject *output = as_object(result);
  const tsproperty *fields = fields_of(input);
  for (uint32_t i = 0; i < input->properties.count; ++i)
    define(output, fields[i].key, get_own(input, i, source), DATA_PROPERTY);
  return result;
}

FFI_METHOD(functions) {
  tsffi_library *library = ffi_library(receiver);
  if (!library)
    return TSV_EXCEPTION;
  if (!library->open)
    return ffi_closed();
  return ffi_copy_properties(library->functions);
}

FFI_METHOD(symbols) {
  tsffi_library *library = ffi_library(receiver);
  if (!library)
    return TSV_EXCEPTION;
  if (!library->open)
    return ffi_closed();
  return ffi_copy_properties(library->symbols);
}

static void *ffi_symbol(tsffi_library *library, const char *name) {
  void *handle = library->resource ? library->resource->handle : NULL;
  if (!handle) {
    ffi_loader_error("dlsym", "symbol was not declared for the linked library");
    return NULL;
  }
  dlerror();
  void *pointer = dlsym(handle, name);
  const char *error = dlerror();
  if (error)
    ffi_loader_error("dlsym", error);
  return pointer;
}

FFI_METHOD(get_symbol) {
  tsv name = tsllvm_rt_arg(args, count, 0);
  if (!is_str(name))
    return ffi_bad_type("Symbol name must be a string");
  tsffi_library *library = ffi_library(receiver);
  if (!library)
    return TSV_EXCEPTION;
  char *bytes = ffi_c_string(as_str(name), "Symbol name");
  if (!bytes)
    return TSV_EXCEPTION;
  if (!library->open) {
    free(bytes);
    return ffi_closed();
  }

  tsobject *symbols = as_object(library->symbols);
  uint64_t slot = own_slot(symbols, as_str(name));
  if (slot != MISSING_SLOT) {
    free(bytes);
    return get_own(symbols, slot, library->symbols);
  }

  void *pointer = ffi_symbol(library, bytes);
  free(bytes);
  if (tsllvm_rt_console_status() == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  tsv address = big_from_u64((uintptr_t)pointer);
  define(symbols, as_str(name), address, DATA_PROPERTY);
  return address;
}

static tsv ffi_library_proto;

static void ffi_accessor(tsv value, const char *name, tscode getter,
                         const char *getter_name, uint8_t flags) {
  tsaccessor *accessor = heap_alloc_layout(sizeof *accessor, HEAP_ACCESSOR);
  *accessor = (tsaccessor){native(getter, getter_name, 0), TSV_UNDEFINED};
  define(as_object(value), ascii(name), (uintptr_t)accessor, ACCESSOR | flags);
}

static tsv ffi_new_library(tsv path, bool linked) {
  char *bytes = NULL;
  if (is_str(path)) {
    bytes = ffi_c_string(as_str(path), "Library path");
    if (!bytes)
      return TSV_EXCEPTION;
  } else if (path != TSV_NULL) {
    return ffi_bad_type("Library path must be a string or null");
  }
  void *handle = linked ? NULL : dlopen(bytes, RTLD_LAZY);
  free(bytes);
  if (!linked && !handle)
    return ffi_loader_error("dlopen", dlerror());

  if (!ffi_library_proto) {
    ffi_library_proto = tsllvm_rt_object_new();
    tsobject *proto = as_object(ffi_library_proto);
    tsv close = native(ffi_close, "close", 0);
    define(proto, ascii("close"), close, DATA_PROPERTY);
    define(proto, well_known_dispose(), close, WRITABLE | CONFIGURABLE);
    define(proto, ascii("getSymbol"), native(ffi_get_symbol, "getSymbol", 0),
           DATA_PROPERTY);
    define(proto, ascii("getSymbols"), native(ffi_symbols, "getSymbols", 0),
           DATA_PROPERTY);
    ffi_accessor(ffi_library_proto, "functions", ffi_functions, "get",
                 ENUMERABLE | CONFIGURABLE);
    ffi_install_callback_methods(proto);
  }

  tsffi_library *library = heap_alloc_layout(sizeof *library, HEAP_FFI_LIBRARY);
  tsv value =
      binary_box(&library->object, ffi_library_proto, TSV_HEAP_FFI_LIBRARY);
  library->resource = NULL;
  if (handle)
    ffi_library_resource(library)->handle = handle;
  library->open = true;
  library->path = path == TSV_NULL ? from_str(empty_string()) : path;
  library->functions = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  library->symbols = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  ffi_accessor(value, "path", ffi_path, "", ENUMERABLE);
  ffi_accessor(value, "symbols", ffi_symbols, "", ENUMERABLE);
  return value;
}

static tsv ffi_invoke_method(tsv receiver, const char *method, const tsv *args,
                             uint64_t count) {
  tsv callee = get_property(receiver, ascii(method));
  if (callee == TSV_EXCEPTION)
    return callee;
  return tsllvm_rt_invoke(callee, receiver, args, count,
                          (const uint8_t *)method, strlen(method));
}

FFI_METHOD(dispose_open) {
  tsv library = tsllvm_rt_capture_value(self, 0);
  return ffi_invoke_method(library, "close", NULL, 0);
}

static tsv ffi_open_result(tsv library, tsv functions) {
  tsv result = tsllvm_rt_object_new();
  define(as_object(result), ascii("lib"), library, DATA_PROPERTY);
  define(as_object(result), ascii("functions"), functions, DATA_PROPERTY);
  tsv disposer = tsllvm_rt_closure(
      ffi_dispose_open, from_str(ascii("[Symbol.dispose]")),
      from_str(ascii("function () { [native code] }")), 0, 0, 1);
  tsllvm_rt_capture_set_value(disposer, 0, library);
  define(as_object(result), well_known_dispose(), disposer, DATA_PROPERTY);
  return result;
}

FFI_METHOD(dlopen) {
  if (tsllvm_rt_arg(args, count, 1) != TSV_UNDEFINED)
    return ffi_bad_value(
        "node:ffi function definitions require compiled signatures");
  tsv library = ffi_new_library(tsllvm_rt_arg(args, count, 0), false);
  if (library == TSV_EXCEPTION)
    return library;
  tsv functions = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  as_object(functions)->properties.nonextensible = true;
  return ffi_open_result(library, functions);
}

FFI_METHOD(dlclose) {
  tsv library = tsllvm_rt_arg(args, count, 0);
  tsv result = ffi_invoke_method(library, "close", NULL, 0);
  return result == TSV_EXCEPTION ? result : TSV_UNDEFINED;
}

FFI_METHOD(dlsym) {
  tsv library = tsllvm_rt_arg(args, count, 0);
  tsv symbol = tsllvm_rt_arg(args, count, 1);
  return ffi_invoke_method(library, "getSymbol", &symbol, 1);
}

static void ffi_install_calls(tsv value) {
  tsobject *object = as_object(value);
  define(object, ascii("dlopen"), native(ffi_dlopen, "dlopen", 2),
         DATA_PROPERTY);
  define(object, ascii("dlclose"), native(ffi_dlclose, "dlclose", 1),
         DATA_PROPERTY);
  define(object, ascii("dlsym"), native(ffi_dlsym, "dlsym", 2), DATA_PROPERTY);
}

void *tsllvm_rt_ffi_open_begin(tsv callee, const tsv *args, uint64_t count,
                               int32_t linked) {
  tsffi_open *state = xrealloc(NULL, sizeof *state);
  *state = (tsffi_open){.library = TSV_UNDEFINED};
  if (!is_function(callee) || as_function(callee)->code != ffi_dlopen ||
      (!linked && tsllvm_rt_arg(args, count, 1) == TSV_UNDEFINED)) {
    static const uint8_t label[] = "dlopen";
    state->result = tsllvm_rt_invoke(callee, TSV_UNDEFINED, args, count, label,
                                     sizeof label - 1);
    return state;
  }
  state->library = ffi_new_library(tsllvm_rt_arg(args, count, 0), linked);
  if (state->library == TSV_EXCEPTION) {
    state->library = TSV_UNDEFINED;
    state->result = TSV_EXCEPTION;
  } else {
    state->functions = object_new(TSV_NULL, TSV_HEAP_OBJECT);
    state->symbols = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  }
  return state;
}

static void ffi_fail_open(tsffi_open *state) {
  tsv error = tsllvm_rt_take_exception();
  if (ffi_invoke_method(state->library, "close", NULL, 0) != TSV_EXCEPTION)
    tsllvm_rt_raise(error);
  state->library = TSV_UNDEFINED;
  state->result = TSV_EXCEPTION;
}

void tsllvm_rt_ffi_open_error(void *opaque, int32_t invalid_type,
                              const char *message) {
  tsffi_open *state = opaque;
  if (state->library == TSV_UNDEFINED)
    return;
  if (invalid_type)
    ffi_bad_type(message);
  else
    ffi_bad_value(message);
  ffi_fail_open(state);
}

void tsllvm_rt_ffi_open_bind(void *opaque, const char *name, tscode wrapper,
                             void *linked_pointer, uint64_t arity) {
  tsffi_open *state = opaque;
  if (state->library == TSV_UNDEFINED)
    return;
  tsffi_library *library = (tsffi_library *)as_object(state->library);
  void *pointer = linked_pointer ? linked_pointer : ffi_symbol(library, name);
  if (tsllvm_rt_console_status() == TSV_EXCEPTION) {
    ffi_fail_open(state);
    return;
  }
  tsv address = big_from_u64((uintptr_t)pointer);
  tsv key = from_str(ascii(name));
  tsv function = tsllvm_rt_closure(
      wrapper, key, from_str(ascii("function () { [native code] }")), arity, 0,
      2);
  tsllvm_rt_capture_set_value(function, 0, state->library);
  tsllvm_rt_capture_set_value(function, 1, address);
  init_function(function);
  define(as_object(function), ascii("pointer"), address, DATA_PROPERTY);
  define(as_object(state->functions), as_str(key), function, DATA_PROPERTY);
  define(as_object(state->symbols), as_str(key), address, DATA_PROPERTY);
}

tsv tsllvm_rt_ffi_open_finish(void *opaque) {
  tsffi_open *state = opaque;
  tsv result = state->result;
  if (state->library != TSV_UNDEFINED) {
    tsffi_library *library = (tsffi_library *)as_object(state->library);
    library->functions = ffi_copy_properties(state->functions);
    library->symbols = state->symbols;
    result = ffi_open_result(state->library, state->functions);
  }
  free(state);
  return result;
}

void *tsllvm_rt_ffi_prepare(tsv self, uint64_t count, uint64_t expected) {
  tsv library = tsllvm_rt_capture_value(self, 0);
  uintptr_t address;
  if (!((tsffi_library *)as_object(library))->open) {
    ffi_closed();
    return NULL;
  }
  if (!ffi_address(tsllvm_rt_capture_value(self, 1), &address))
    return NULL;
  if (!address) {
    ffi_closed();
    return NULL;
  }
  if (count != expected) {
    char message[128];
    snprintf(message, sizeof message,
             "Invalid argument count: expected %" PRIu64 ", got %" PRIu64,
             expected, count);
    ffi_bad_value(message);
    return NULL;
  }
  return (void *)address;
}

static int32_t ffi_argument_error(uint64_t index, const char *description) {
  char message[128];
  snprintf(message, sizeof message, "Argument %" PRIu64 " %s", index,
           description);
  ffi_bad_value(message);
  return 0;
}

static int32_t ffi_pointer_argument(tsv value, uint64_t index, uint64_t *bits,
                                    char **temporary) {
  if (value == TSV_UNDEFINED || value == TSV_NULL) {
    *bits = 0;
    return 1;
  }
  if (is_str(value)) {
    char label[64];
    snprintf(label, sizeof label, "Argument %" PRIu64, index);
    *temporary = ffi_c_string(as_str(value), label);
    *bits = (uintptr_t)*temporary;
    return *temporary != NULL;
  }
  if (is_bigint(value)) {
    uintptr_t address;
    if (!ffi_address(value, &address))
      return ffi_argument_error(index, "must be a non-negative pointer bigint");
    *bits = address;
    return 1;
  }
  tsbuffer *buffer;
  tsview *view = NULL;
  if (binary_brand(value, TSV_HEAP_TYPED_ARRAY) ||
      binary_brand(value, TSV_HEAP_DATA_VIEW)) {
    view = (tsview *)as_object(value);
    buffer = view_buffer(view);
    if (buffer->detached)
      return ffi_argument_error(
          index, "is an ArrayBufferView backed by a detached ArrayBuffer");
  } else if (binary_brand(value, TSV_HEAP_BUFFER) &&
             !((tsbuffer *)as_object(value))->shared) {
    buffer = (tsbuffer *)as_object(value);
    if (buffer->detached)
      return ffi_argument_error(index, "is a detached ArrayBuffer");
  } else {
    return ffi_argument_error(
        index, "must be a buffer, an ArrayBuffer, a string, or a bigint");
  }

  *bits = ffi_binary_address(buffer, view);
  return 1;
}

static int32_t ffi_int_argument(tsv value, uint64_t index, double min,
                                double max, const char *description,
                                uint64_t *bits) {
  if (!ffi_number_in_range(value, min, max) ||
      (max >= INT32_MAX && to_d(value) == 0 && signbit(to_d(value))))
    return ffi_argument_error(index, description);
  *bits = (uint64_t)(int64_t)to_d(value);
  return 1;
}

int32_t tsllvm_rt_ffi_convert(tsv value, uint64_t kind, uint64_t index,
                              uint64_t *bits, char **temporary) {
  if (kind == 'c')
    kind = CHAR_MIN < 0 ? 'b' : 'B';
  switch (kind) {
#define FFI_CONVERT_Integer(type, min, max, description)                       \
  return ffi_int_argument(value, index, min, max, "must be " description, bits);
#define FFI_CONVERT_Wide(type, min, max, description)                          \
  return ffi_integer64(value, (min) < 0, bits)                                 \
             ? 1                                                               \
             : ffi_argument_error(index, "must be " description);
#define FFI_CONVERT_Float(type, raw_type, unused, description)                 \
  {                                                                            \
    if (!is_num(value))                                                        \
      return ffi_argument_error(index, "must be " description);                \
    type number = (type)to_d(value);                                           \
    raw_type raw;                                                              \
    memcpy(&raw, &number, sizeof raw);                                         \
    *bits = raw;                                                               \
    return 1;                                                                  \
  }
#define FFI_SCALAR(js, constant, code, name, type, ffi_name, box, category, a, \
                   b, description)                                             \
  case code:                                                                   \
    FFI_CONVERT_##category(type, a, b, description)
#include "tsllvm_ffi_types.def"
#undef FFI_SCALAR
#undef FFI_CONVERT_Float
#undef FFI_CONVERT_Wide
#undef FFI_CONVERT_Integer
  case 'p':
    return ffi_pointer_argument(value, index, bits, temporary);
  default:
    fatal("invalid compiled FFI type");
  }
}

tsv tsllvm_rt_ffi_box(uint64_t kind, uint64_t bits) {
  switch (kind) {
  case 'c':
    return from_d((char)bits);
#define FFI_BOX_Integer(type, box, unused) return box((type)bits);
#define FFI_BOX_Wide(type, box, unused) FFI_BOX_Integer(type, box, unused)
#define FFI_BOX_Float(type, box, raw_type)                                     \
  {                                                                            \
    raw_type raw = bits;                                                       \
    type number;                                                               \
    memcpy(&number, &raw, sizeof number);                                      \
    return box(number);                                                        \
  }
#define FFI_SCALAR(js, constant, code, name, type, ffi_name, box, category, a, \
                   ...)                                                        \
  case code:                                                                   \
    FFI_BOX_##category(type, box, a)
#include "tsllvm_ffi_types.def"
#undef FFI_SCALAR
#undef FFI_BOX_Float
#undef FFI_BOX_Wide
#undef FFI_BOX_Integer
  case 'p':
    return big_from_u64(bits);
  default:
    fatal("invalid compiled FFI return type");
  }
}

void tsllvm_rt_ffi_free_strings(char **strings, uint64_t count) {
  for (uint64_t i = 0; i < count; ++i)
    free(strings[i]);
}

#include "tsllvm_ffi_callbacks.c"

#undef FFI_METHOD
