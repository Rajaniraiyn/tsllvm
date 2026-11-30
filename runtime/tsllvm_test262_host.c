// Explicit host hooks for the conformance profile.
static tsv test262_detach(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          tsv new_target) {
  (void)self;
  (void)receiver;
  (void)new_target;
  tsv value = array_argument(args, n, 0);
  if (!binary_brand(value, TSV_HEAP_BUFFER) ||
      ((tsbuffer *)as_object(value))->shared) {
    type_error("$262.detachArrayBuffer requires an ArrayBuffer");
    return TSV_EXCEPTION;
  }
  if (n > 1) {
    type_error("ArrayBuffer has no detach key");
    return TSV_EXCEPTION;
  }
  tsbuffer *buffer = (tsbuffer *)as_object(value);
  if (!buffer->external)
    free(buffer->bytes);
  detach_buffer(buffer);
  return TSV_UNDEFINED;
}

static tsv test262_gc(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)n;
  (void)new_target;
  static const char message[] =
      "The runtime does not expose garbage collection";
  tsllvm_rt_throw_error("Error", 5, message, sizeof message - 1);
  return TSV_EXCEPTION;
}

static tsv install_test262(void);

static tsv test262_create_realm(tsv self, tsv receiver, const tsv *args,
                                uint64_t n, tsv new_target) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)n;
  (void)new_target;
  tsrealm *realm = calloc(1, sizeof *realm);
  if (!realm)
    abort();
  tsrealm *saved = active_realm;
  active_realm = realm;
  tsv host = install_test262();
  active_realm = saved;
  return host;
}

static tsv install_test262(void) {
  tsv global = tsllvm_rt_realm_global();
  install_async_constructors(global);
  tsv host = object_new(object_prototype, TSV_HEAP_OBJECT);
  define(as_object(host), ascii("global"), global, DATA_PROPERTY);
  define(as_object(host), ascii("createRealm"),
         native(test262_create_realm, "createRealm", 0), DATA_PROPERTY);
  define(as_object(host), ascii("detachArrayBuffer"),
         native(test262_detach, "detachArrayBuffer", 1), DATA_PROPERTY);
  define(as_object(host), ascii("gc"), native(test262_gc, "gc", 0),
         DATA_PROPERTY);
  define(as_object(global), ascii("$262"), host, WRITABLE | CONFIGURABLE);
  return host;
}

void tsllvm_rt_test262_install(void) { (void)install_test262(); }
