// libffi supplies executable, per-registration C ABIs. Outbound calls still
// use the compiler's typed LLVM wrappers.
#if __has_include(<ffi.h>)
#include <ffi.h>
#endif

#if defined(FFI_CLOSURES) && FFI_CLOSURES
#include <limits.h>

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
  tsffi_resource *resource;
  tsv function;
  const void *thread;
  void *closure;
  void *address;
  ffi_cif interface;
  char result;
  char *kinds;
  ffi_type *arguments[];
};

static size_t ffi_callback_bytes(unsigned length) {
  return sizeof(tsffi_callback) + (sizeof(ffi_type *) + 1) * length;
}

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
#define LOAD_TYPE(kind, ffi_name)                                              \
  ffi_callbacks.types[kind] = dlsym(handle, "ffi_type_" #ffi_name);
#define FFI_SCALAR(js, constant, code, name, type, ffi_name, box, ...)         \
  LOAD_TYPE(code, ffi_name)
#include "tsllvm_ffi_types.def"
#undef FFI_SCALAR
  LOAD_TYPE('p', pointer)
  LOAD_TYPE('v', void)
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
#define FFI_TYPE(name, constant, kind) {name, kind},
#define FFI_ALIAS(name, kind) {name, kind},
#define FFI_SCALAR(name, constant, kind, ...) FFI_TYPE(name, constant, kind)
#include "tsllvm_ffi_types.def"
#undef FFI_SCALAR
#undef FFI_ALIAS
#undef FFI_TYPE
  };
  for (size_t i = 0; i < sizeof types / sizeof *types; ++i) {
    if (strcmp(name, types[i].name) == 0) {
      free(name);
      char kind = types[i].kind;
      return kind == 'c' ? (CHAR_MIN < 0 ? 'b' : 'B') : kind;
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
#define FFI_SCALAR(js, constant, code, name, ...)                              \
  case code:                                                                   \
    return ffi_read_##name(value);
#include "tsllvm_ffi_types.def"
#undef FFI_SCALAR
  case 'p':
    return big_from_u64((uintptr_t)*(void *const *)value);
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
  switch (kind) {
#define FFI_RETURN_Integer(type, min, max)                                     \
  if (!ffi_number_in_range(value, min, max))                                   \
    return false;                                                              \
  /* libffi requires register-sized storage for narrow integral results. */    \
  if ((min) < 0)                                                               \
    *(ffi_sarg *)result = (ffi_sarg)to_d(value);                               \
  else                                                                         \
    *(ffi_arg *)result = (ffi_arg)to_d(value);                                 \
  return true;
#define FFI_RETURN_Wide(type, min, max)                                        \
  {                                                                            \
    uint64_t bits;                                                             \
    if (!is_bigint(value) || !ffi_integer64(value, (min) < 0, &bits))          \
      return false;                                                            \
    memcpy(result, &bits, sizeof bits);                                        \
    return true;                                                               \
  }
#define FFI_RETURN_Float(type, raw, unused)                                    \
  if (!is_num(value))                                                          \
    return false;                                                              \
  *(type *)result = (type)to_d(value);                                         \
  return true;
#define FFI_SCALAR(js, constant, code, name, type, ffi_name, box, category, a, \
                   b, description)                                             \
  case code:                                                                   \
    FFI_RETURN_##category(type, a, b)
#include "tsllvm_ffi_types.def"
#undef FFI_SCALAR
#undef FFI_RETURN_Float
#undef FFI_RETURN_Wide
#undef FFI_RETURN_Integer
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
  if (callback->resource->closing)
    ffi_callback_abort(
        "Callbacks cannot be invoked while their library closes");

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

static void ffi_destroy_callbacks(tsffi_callback *callback) {
  while (callback) {
    tsffi_callback *next = callback->next;
    ffi_free_callback(callback);
    callback = next;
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
  size_t bytes = ffi_callback_bytes(length);
  tsffi_callback *callback = xrealloc(NULL, bytes);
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

  tsffi_resource *resource = ffi_library_resource(library);
  callback->resource = resource;
  callback->next = resource->callbacks;
  resource->callbacks = callback;
  heap_charge_allocation(bytes + sizeof(ffi_closure));
  return big_from_u64((uintptr_t)callback->address);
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
  if (!library->resource)
    return ffi_bad_value("Callback not found");
  tsffi_callback **slot = &library->resource->callbacks;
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

#else
static void ffi_destroy_callbacks(tsffi_callback *callbacks) {
  (void)callbacks;
}
static void ffi_install_callback_methods(tsobject *proto) { (void)proto; }
#endif
