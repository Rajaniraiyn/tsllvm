// libffi supplies executable, per-registration C ABIs. Outbound calls still
// use the compiler's typed LLVM wrappers.
#if __has_include(<ffi.h>)
#include <ffi.h>
#endif

#if defined(FFI_CLOSURES) && FFI_CLOSURES
#include <limits.h>

#define CALLBACK_SCALARS(X)                                                    \
  X('b', int8_t, sint8, from_d)                                                \
  X('B', uint8_t, uint8, from_d)                                               \
  X('s', int16_t, sint16, from_d)                                              \
  X('S', uint16_t, uint16, from_d)                                             \
  X('i', int32_t, sint32, from_d)                                              \
  X('I', uint32_t, uint32, from_d)                                             \
  X('l', int64_t, sint64, big_from_i64)                                        \
  X('L', uint64_t, uint64, ffi_box_uint64)                                     \
  X('f', float, float, from_d)                                                 \
  X('d', double, double, from_d)

static struct {
  void *handle;
  __typeof__(&ffi_prep_cif) prepare;
  __typeof__(&ffi_closure_alloc) allocate;
  __typeof__(&ffi_closure_free) release;
  __typeof__(&ffi_prep_closure_loc) bind;
  ffi_type *types[128];
} ffi_callbacks;

struct tsffi_callback {
  tsffi_callback *next;
  tsv function;
  const void *thread;
  void *closure;
  void *address;
  ffi_cif interface;
  char result;
  char *kinds;
  ffi_type *arguments[];
};

static _Thread_local char ffi_callback_thread;

static bool ffi_load_callbacks(void) {
  if (ffi_callbacks.handle)
    return true;
#if defined(__APPLE__)
  void *handle = dlopen("libffi.dylib", RTLD_NOW | RTLD_LOCAL);
#else
  void *handle = dlopen("libffi.so.8", RTLD_NOW | RTLD_LOCAL);
#endif
  if (!handle)
    return false;
  ffi_callbacks.prepare = dlsym(handle, "ffi_prep_cif");
  ffi_callbacks.allocate = dlsym(handle, "ffi_closure_alloc");
  ffi_callbacks.release = dlsym(handle, "ffi_closure_free");
  ffi_callbacks.bind = dlsym(handle, "ffi_prep_closure_loc");
  if (!ffi_callbacks.prepare || !ffi_callbacks.allocate ||
      !ffi_callbacks.release || !ffi_callbacks.bind) {
    dlclose(handle);
    return false;
  }
#define LOAD_TYPE(kind, type, ffi_name, box)                                   \
  ffi_callbacks.types[kind] = dlsym(handle, "ffi_type_" #ffi_name);
  CALLBACK_SCALARS(LOAD_TYPE)
  LOAD_TYPE('p', void *, pointer, unused)
  LOAD_TYPE('v', void, void, unused)
#undef LOAD_TYPE
  ffi_callbacks.handle = handle;
  return true;
}

static char ffi_callback_kind(tsv value, const char *label) {
  if (!is_str(value)) {
    char message[128];
    snprintf(message, sizeof message, "%s must be a string", label);
    ffi_bad_type(message);
    return 0;
  }
  char *name = ffi_c_string(as_str(value), label);
  if (!name)
    return 0;
  static const struct {
    const char *name;
    char kind;
  } types[] = {
      {"void", 'v'},        {"char", CHAR_MIN < 0 ? 'b' : 'B'},
      {"int8", 'b'},        {"i8", 'b'},
      {"uint8", 'B'},       {"u8", 'B'},
      {"bool", 'B'},        {"int16", 's'},
      {"i16", 's'},         {"uint16", 'S'},
      {"u16", 'S'},         {"int32", 'i'},
      {"i32", 'i'},         {"uint32", 'I'},
      {"u32", 'I'},         {"int64", 'l'},
      {"i64", 'l'},         {"uint64", 'L'},
      {"u64", 'L'},         {"float32", 'f'},
      {"f32", 'f'},         {"float", 'f'},
      {"float64", 'd'},     {"f64", 'd'},
      {"double", 'd'},      {"pointer", 'p'},
      {"ptr", 'p'},         {"string", 'p'},
      {"str", 'p'},         {"buffer", 'p'},
      {"arraybuffer", 'p'}, {"function", 'p'},
  };
  for (size_t i = 0; i < sizeof types / sizeof *types; ++i) {
    if (strcmp(name, types[i].name) == 0) {
      free(name);
      return types[i].kind;
    }
  }
  size_t length = strlen(name) + sizeof "Unsupported FFI type: ";
  char *message = xrealloc(NULL, length);
  snprintf(message, length, "Unsupported FFI type: %s", name);
  ffi_bad_value(message);
  free(message);
  free(name);
  return 0;
}

static tsv ffi_callback_argument(char kind, const void *value) {
  switch (kind) {
#define BOX_TYPE(kind, type, ffi_name, box)                                    \
  case kind:                                                                   \
    return box(*(const type *)value);
    CALLBACK_SCALARS(BOX_TYPE)
#undef BOX_TYPE
  case 'p':
    return ffi_box_uint64((uintptr_t)*(void *const *)value);
  default:
    fatal("invalid FFI callback argument type");
  }
}

static bool ffi_callback_result(char kind, tsv value, void *result) {
  if (kind == 'v')
    return true;
  if (kind == 'p') {
    uintptr_t pointer = 0;
    if (!nullish(value) && !ffi_address(value, &pointer))
      return false;
    *(void **)result = (void *)pointer;
    return true;
  }
  uint64_t bits;
  switch (kind) {
#define RETURN_INTEGER(code, type, min, max)                                   \
  case code:                                                                   \
    if (!ffi_number_in_range(value, min, max))                                 \
      return false;                                                            \
    *(type *)result = (type)to_d(value);                                       \
    return true;
    RETURN_INTEGER('b', ffi_sarg, INT8_MIN, INT8_MAX)
    RETURN_INTEGER('B', ffi_arg, 0, UINT8_MAX)
    RETURN_INTEGER('s', ffi_sarg, INT16_MIN, INT16_MAX)
    RETURN_INTEGER('S', ffi_arg, 0, UINT16_MAX)
    RETURN_INTEGER('i', ffi_sarg, INT32_MIN, INT32_MAX)
    RETURN_INTEGER('I', ffi_arg, 0, UINT32_MAX)
#undef RETURN_INTEGER
  case 'l':
  case 'L':
    if (!is_bigint(value) || !ffi_integer64(value, kind == 'l', &bits))
      return false;
    memcpy(result, &bits, sizeof bits);
    return true;
  case 'f':
    if (!is_num(value))
      return false;
    *(float *)result = (float)to_d(value);
    return true;
  case 'd':
    if (!is_num(value))
      return false;
    *(double *)result = to_d(value);
    return true;
  default:
    fatal("invalid FFI callback return type");
  }
}

static RT_NORETURN void ffi_callback_abort(const char *message) {
  fputs(message, stderr);
  fputc('\n', stderr);
  abort();
}

static void ffi_callback_invoke(ffi_cif *interface, void *result, void **args,
                                void *context) {
  tsffi_callback *callback = context;
  if (callback->thread != &ffi_callback_thread)
    ffi_callback_abort(
        "Callbacks can only be invoked on the system thread they "
        "were created on");

  tsv *values = interface->nargs
                    ? xrealloc(NULL, sizeof *values * interface->nargs)
                    : NULL;
  for (unsigned i = 0; i < interface->nargs; ++i)
    values[i] = ffi_callback_argument(callback->kinds[i], args[i]);
  static const uint8_t name[] = "FFI callback";
  tsv value = tsllvm_rt_invoke(callback->function, TSV_UNDEFINED, values,
                               interface->nargs, name, sizeof name - 1);
  free(values);
  if (value == TSV_EXCEPTION)
    ffi_callback_abort("Callbacks cannot throw an exception");
  if (has_object_kind(value, TSV_HEAP_PROMISE))
    ffi_callback_abort("Callbacks cannot return promises");
  if (!ffi_callback_result(callback->result, value, result))
    ffi_callback_abort("Callback returned invalid value for declared FFI type");
}

static void ffi_free_callback(tsffi_callback *callback) {
  if (callback->closure)
    ffi_callbacks.release(callback->closure);
  free(callback);
}

static void ffi_destroy_callbacks(tsffi_library *library) {
  while (library->callbacks) {
    tsffi_callback *callback = library->callbacks;
    library->callbacks = callback->next;
    ffi_free_callback(callback);
  }
}

static tsv ffi_callback_unavailable(void) {
  return ffi_error("Error", "ERR_FFI_CALL_FAILED",
                   "Unable to load native FFI callback support");
}

static bool ffi_parse_callback(tsv signature, char *result, tsv *parameters) {
  tsstr *return_key = ascii("return"), *arguments_key = ascii("arguments");
  tsv has_return = has_property(signature, return_key);
  if (has_return == TSV_EXCEPTION)
    return false;
  tsv has_arguments = has_property(signature, arguments_key);
  if (has_arguments == TSV_EXCEPTION)
    return false;
  if (has_return == TSV_TRUE) {
    tsv type = get_property(signature, return_key);
    if (type == TSV_EXCEPTION)
      return false;
    *result =
        ffi_callback_kind(type, "Return value type of function <callback>");
    if (!*result)
      return false;
  }
  if (has_arguments == TSV_TRUE) {
    *parameters = get_property(signature, arguments_key);
    if (*parameters == TSV_EXCEPTION)
      return false;
    if (!is_array(*parameters)) {
      ffi_bad_type("Arguments list of function <callback> must be an array");
      return false;
    }
  }
  return true;
}

static bool ffi_callback_parameters(tsffi_callback *callback, tsv parameters,
                                    unsigned length) {
  for (unsigned i = 0; i < length; ++i) {
    char index[24];
    snprintf(index, sizeof index, "%u", i);
    tsv type = get_property(parameters, ascii(index));
    if (type == TSV_EXCEPTION)
      return false;
    char label[96];
    snprintf(label, sizeof label, "Argument %u of function <callback>", i);
    char kind = ffi_callback_kind(type, label);
    if (!kind)
      return false;
    if (kind == 'v') {
      char message[128];
      snprintf(
          message, sizeof message,
          "%s must not be 'void'; use an empty array for no-argument functions",
          label);
      ffi_bad_value(message);
      return false;
    }
    callback->kinds[i] = kind;
    callback->arguments[i] = ffi_callbacks.types[(unsigned char)kind];
    if (!callback->arguments[i]) {
      ffi_callback_unavailable();
      return false;
    }
  }
  return true;
}

FFI_METHOD(register_callback) {
  tsv signature = tsllvm_rt_arg(args, count, 0);
  tsv function = signature;
  tsv parameters = TSV_UNDEFINED;
  char result = 'v';
  if (!is_function(signature)) {
    if (!is_object(signature) || is_array(signature))
      return ffi_bad_type(
          "First argument must be a function or a signature object");
    function = tsllvm_rt_arg(args, count, 1);
    if (!is_function(function))
      return ffi_bad_type("Second argument must be a function");
    if (!ffi_parse_callback(signature, &result, &parameters))
      return TSV_EXCEPTION;
  }
  if (!ffi_load_callbacks() || !ffi_callbacks.types[(unsigned char)result])
    return ffi_callback_unavailable();

  unsigned length = parameters == TSV_UNDEFINED
                        ? 0
                        : ((tsarray *)as_object(parameters))->length;
  tsffi_callback *callback = xrealloc(
      NULL, sizeof *callback + (sizeof *callback->arguments + 1) * length);
  *callback = (tsffi_callback){.function = function,
                               .thread = &ffi_callback_thread,
                               .result = result,
                               .kinds = (char *)(callback->arguments + length)};
  if (!ffi_callback_parameters(callback, parameters, length)) {
    ffi_free_callback(callback);
    return TSV_EXCEPTION;
  }
  // Signature accessors can reenter JS and close the library.
  tsffi_library *library = ffi_library(receiver);
  if (!library || !library->open) {
    ffi_free_callback(callback);
    return library ? ffi_closed() : TSV_EXCEPTION;
  }
  const char *failure = NULL;
  if (ffi_callbacks.prepare(&callback->interface, FFI_DEFAULT_ABI, length,
                            ffi_callbacks.types[(unsigned char)result],
                            callback->arguments) != FFI_OK) {
    failure = "ffi_prep_cif failed";
  } else if (!(callback->closure = ffi_callbacks.allocate(
                   sizeof(ffi_closure), &callback->address))) {
    failure = "ffi_closure_alloc failed";
  } else if (ffi_callbacks.bind(callback->closure, &callback->interface,
                                ffi_callback_invoke, callback,
                                callback->address) != FFI_OK) {
    failure = "ffi_prep_closure_loc failed";
  }
  if (failure) {
    ffi_free_callback(callback);
    return ffi_error("Error", "ERR_FFI_CALL_FAILED", failure);
  }

  callback->next = library->callbacks;
  library->callbacks = callback;
  return ffi_box_uint64((uintptr_t)callback->address);
}

FFI_METHOD(unregister_callback) {
  tsffi_library *library = ffi_library(receiver);
  if (!library)
    return TSV_EXCEPTION;
  if (!library->open)
    return ffi_closed();
  uintptr_t address;
  if (!ffi_labeled_address(tsllvm_rt_arg(args, count, 0), &address,
                           "first argument"))
    return TSV_EXCEPTION;
  tsffi_callback **slot = &library->callbacks;
  while (*slot && (uintptr_t)(*slot)->address != address)
    slot = &(*slot)->next;
  if (!*slot)
    return ffi_bad_value("Callback not found");
  tsffi_callback *callback = *slot;
  *slot = callback->next;
  ffi_free_callback(callback);
  return TSV_UNDEFINED;
}

static void ffi_install_callback_methods(tsobject *proto) {
  define(proto, ascii("registerCallback"),
         native(ffi_register_callback, "registerCallback", 0), DATA_PROPERTY);
  define(proto, ascii("unregisterCallback"),
         native(ffi_unregister_callback, "unregisterCallback", 0),
         DATA_PROPERTY);
}

#undef CALLBACK_SCALARS
#else
static void ffi_destroy_callbacks(tsffi_library *library) { (void)library; }
static void ffi_install_callback_methods(tsobject *proto) { (void)proto; }
#endif
