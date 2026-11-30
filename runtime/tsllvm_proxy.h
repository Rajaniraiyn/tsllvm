// Shared entry points for Proxy exotic objects. Each semantic operation
// tests the kind before accessing ordinary storage.
typedef enum {
  PROXY_GET_PROTO,
  PROXY_SET_PROTO,
  PROXY_IS_EXTENSIBLE,
  PROXY_PREVENT_EXTENSIONS,
  PROXY_GET_OWN,
  PROXY_DEFINE,
  PROXY_HAS,
  PROXY_GET,
  PROXY_SET,
  PROXY_DELETE,
  PROXY_KEYS,
  PROXY_APPLY,
  PROXY_CONSTRUCT,
} tsproxy_operation;

typedef struct requested_descriptor requested_descriptor;

typedef struct {
  tsstr *key;
  tsv receiver, data;
  const tsv *args;
  uint64_t count;
  void *out;
  const requested_descriptor *descriptor;
  bool strict;
} tsproxy_request;

static tsv proxy_dispatch(tsv proxy, tsproxy_operation operation,
                          tsproxy_request request);

#define PROXY_DISPATCH(value, operation, ...)                                  \
  proxy_dispatch(value, PROXY_##operation, (tsproxy_request){__VA_ARGS__})

// The native linker folds this flag after checking the program's access to
// the constructor. Keep it mutable here so Clang preserves the load.
extern bool tsllvm_rt_proxy_enabled;

RT_INLINE bool intrinsic_available(enum intrinsic_id id) {
  return (id != INTR_Proxy && id != INTR_Proxy_revocable) ||
         tsllvm_rt_proxy_enabled;
}

RT_INLINE bool proxy_kind(unsigned kind) {
  return __builtin_expect(
      (kind == TSV_HEAP_PROXY || kind == TSV_HEAP_CALLABLE_PROXY) &&
          tsllvm_rt_proxy_enabled,
      false);
}

RT_INLINE bool is_proxy(tsv value) {
  return is_object(value) && proxy_kind(as_object(value)->header.kind);
}

typedef struct {
  tsobject object;
  tsv target, handler;
} tsproxy;

// Callable proxies use the same native entry ABI as ordinary functions.
// Their two internal slots live in the native closure's capture storage.
static tsv *proxy_target_slot(tsv value) {
  return is_function(value) ? &as_function(value)->captures[0].value
                            : &((tsproxy *)as_object(value))->target;
}

static tsv *proxy_handler_slot(tsv value) {
  return is_function(value) ? &as_function(value)->captures[1].value
                            : &((tsproxy *)as_object(value))->handler;
}

static tsv proxy_falsish(tsproxy_operation operation, tsstr *key);
static tsv proxy_revoked_error(const char *operation);

static bool is_array(tsv value);

static tsv is_array_exotic(tsv value, const char *operation) {
  while (is_proxy(value)) {
    value = *proxy_target_slot(value);
    if (value == TSV_NULL)
      return proxy_revoked_error(operation);
  }
  return from_bool(is_array(value));
}
