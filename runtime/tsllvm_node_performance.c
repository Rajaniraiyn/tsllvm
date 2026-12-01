static struct timespec process_high_resolution_time(void);

static struct timespec node_perf_monotonic_origin;
static double node_perf_epoch_origin;
static tsv node_perf_constructor, node_perf_original, node_perf_replacement;
static bool node_perf_replaced;
static tsstr *node_perf_brand;

static void node_performance_start(void) {
  node_perf_monotonic_origin = process_high_resolution_time();
  struct timespec wall = {0};
  clock_gettime(CLOCK_REALTIME, &wall);
  node_perf_epoch_origin =
      wall.tv_sec * 1000.0 + (wall.tv_nsec / 1000) / 1000.0;
}

#define PERFORMANCE_NATIVE(name)                                               \
  static tsv node_performance_##name(                                          \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t n __attribute__((unused)), NATIVE_NEW_TARGET)

static bool node_performance_receiver(tsv value) {
  if (is_object(value) && !is_function(value)) {
    tsv own = own_matches(value, from_key(node_perf_brand), 0);
    if (own != TSV_FALSE)
      return own == TSV_TRUE;
  }
  node_error_ascii("TypeError", "ERR_INVALID_THIS",
                   "Value of \"this\" must be of type Performance");
  return false;
}

PERFORMANCE_NATIVE(now) {
  if (!node_performance_receiver(receiver))
    return TSV_EXCEPTION;
  struct timespec stamp = process_high_resolution_time();
  return from_d((stamp.tv_sec - node_perf_monotonic_origin.tv_sec) * 1000.0 +
                (stamp.tv_nsec - node_perf_monotonic_origin.tv_nsec) / 1e6);
}

PERFORMANCE_NATIVE(time_origin) {
  if (!node_performance_receiver(receiver))
    return TSV_EXCEPTION;
  return from_d(node_perf_epoch_origin);
}

PERFORMANCE_NATIVE(call) {
  return type_error(
      "Class constructor Performance cannot be invoked without 'new'");
}

PERFORMANCE_NATIVE(construct) {
  return node_error_ascii("TypeError", "ERR_ILLEGAL_CONSTRUCTOR",
                          "Illegal constructor");
}

static tsv node_performance_constructor(void) {
  if (!node_perf_constructor) {
    tsv proto = object_new(object_prototype, TSV_HEAP_OBJECT);
    node_perf_brand = new_symbol(ascii("performance"));
    node_perf_constructor =
        builtin_constructor(node_performance_call, node_performance_construct,
                            "Performance", 0, proto);
    define(as_object(proto), well_known_toStringTag(),
           from_str(ascii("Performance")), CONFIGURABLE);
    install_builtin_method(proto, "now", node_performance_now, 0);
    builtin_accessor_with_attrs(
        proto, ascii("timeOrigin"),
        native(node_performance_time_origin, "get timeOrigin", 0),
        TSV_UNDEFINED, ENUMERABLE | CONFIGURABLE);
  }
  return node_perf_constructor;
}

static tsv node_performance_object(void) {
  if (!node_perf_original) {
    tsv ctor = node_performance_constructor();
    tsv proto = get_property(ctor, key_prototype());
    node_perf_original = object_new(proto, TSV_HEAP_OBJECT);
    define(as_object(node_perf_original), node_perf_brand, TSV_TRUE,
           DATA_PROPERTY);
  }
  return node_perf_original;
}

PERFORMANCE_NATIVE(get) {
  return node_perf_replaced ? node_perf_replacement : node_performance_object();
}

PERFORMANCE_NATIVE(set) {
  node_perf_replacement = array_argument(args, n, 0);
  node_perf_replaced = true;
  return TSV_UNDEFINED;
}

static tsv load_node_perf_hooks(void) {
  tsv module = tsllvm_rt_object_new();
  define(as_object(module), ascii("performance"), node_performance_object(),
         DATA_PROPERTY);
  return module;
}

#undef PERFORMANCE_NATIVE
