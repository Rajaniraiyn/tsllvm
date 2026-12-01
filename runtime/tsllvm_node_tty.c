static tsv node_tty_isatty(tsv self, tsv receiver, const tsv *args, uint64_t n,
                           NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = array_argument(args, n, 0);
  if (!is_num(value))
    return TSV_FALSE;
  double fd = to_d(value);
  if (!(fd >= 0 && fd <= INT32_MAX) || trunc(fd) != fd)
    return TSV_FALSE;
  return from_bool(isatty((int)fd) == 1);
}

static tsv load_node_tty(void) {
  tsv module = tsllvm_rt_object_new();
  tsv method = native(node_tty_isatty, "isatty", 1);
  as_function(method)->ordinary = true;
  define(as_object(module), ascii("isatty"), method, DATA_PROPERTY);
  return module;
}
