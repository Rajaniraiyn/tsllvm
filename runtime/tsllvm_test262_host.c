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

typedef struct tscompiled_script {
  struct tscompiled_script *next;
  tsstr *source;
  tsmodule_entry run;
} tscompiled_script;

static tscompiled_script *test262_scripts;

tsv *tsllvm_rt_test262_lexical_ref(const uint8_t *name, uint64_t length) {
  tsrealm_lexical *binding = find_realm_lexical(str_from_wtf8(name, length));
  if (!binding)
    abort();
  return &binding->value;
}

void tsllvm_rt_test262_register(const uint8_t *source, uint64_t length,
                                tsmodule_entry run) {
  tscompiled_script *script = heap_alloc_layout(sizeof *script, HEAP_LEAF);
  *script = (tscompiled_script){.next = test262_scripts,
                                .source = str_from_wtf8(source, length),
                                .run = run};
  test262_scripts = script;
}

static tsv test262_eval_script(tsv self, tsv receiver, const tsv *args,
                               uint64_t n, tsv new_target) {
  (void)self;
  (void)receiver;
  (void)new_target;
  tsv value = array_argument(args, n, 0);
  if (!is_str(value)) {
    type_error("$262.evalScript requires a string");
    return TSV_EXCEPTION;
  }
  for (tscompiled_script *script = test262_scripts; script;
       script = script->next)
    if (str_eq(script->source, as_str(value)))
      return script->run();
  return reject_dynamic_source();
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
  realm->next = primary_realm.next;
  primary_realm.next = realm;
  tsllvm_rt_multiple_realms = true;
  tsrealm *saved = enter_realm(realm);
  tsv host = install_test262();
  leave_realm(saved);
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
  define(as_object(host), ascii("evalScript"),
         native(test262_eval_script, "evalScript", 1), DATA_PROPERTY);
  define(as_object(host), ascii("gc"), native(test262_gc, "gc", 0),
         DATA_PROPERTY);
  define(as_object(global), ascii("$262"), host, WRITABLE | CONFIGURABLE);
  return host;
}

void tsllvm_rt_test262_install(void) {
  host_ignore_unhandled_rejections = true;
  (void)install_test262();
}
