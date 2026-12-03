// Node installs a shared warning prototype on eligible partial exports.
static tsv cjs_warning_prototype;

static void cjs_warn_property(tsv property) {
  tsstr *name = is_symbol(property)
                    ? symbol_description_string(as_str(property))
                    : as_str(property);
  CONSOLE_LINE(text);
  put_cstr(&text, "Accessing non-existent property '");
  put_str(&text, name);
  put_cstr(&text, "' of module exports inside circular dependency");
  tsstr *message = str_alloc(text.len);
  memcpy(message->units, text.units, text.len * sizeof(uint16_t));
  dispose_line(&text);
  enqueue_warning("Warning", message);
}

static tsv cjs_cycle_get(tsv self, tsv receiver, const tsv *args, uint64_t n,
                         NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv target = tsllvm_rt_arg(args, n, 0);
  tsv property = tsllvm_rt_arg(args, n, 1);
  tsstr *key = as_str(property);
  tsv found = has_property(target, key);
  if (found == TSV_EXCEPTION)
    return found;
  if (found == TSV_TRUE || str_eq(key, ascii("__esModule")))
    return get_property(target, key);
  cjs_warn_property(property);
  return TSV_UNDEFINED;
}

static tsv cjs_cycle_descriptor(tsv self, tsv receiver, const tsv *args,
                                uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv target = tsllvm_rt_arg(args, n, 0);
  tsv property = tsllvm_rt_arg(args, n, 1);
  tsstr *key = as_str(property);
  tsv descriptor = get_own_property_descriptor(target, key);
  if (descriptor == TSV_UNDEFINED && !str_eq(key, ascii("__esModule")))
    cjs_warn_property(property);
  return descriptor;
}

static tsv cjs_cycle_prototype(void) {
  if (!cjs_warning_prototype) {
    tsv target = object_new(object_prototype, TSV_HEAP_OBJECT);
    tsv handler = object_new(TSV_NULL, TSV_HEAP_OBJECT);
    define(as_object(handler), ascii("get"), native(cjs_cycle_get, "get", 2),
           DATA_PROPERTY);
    define(as_object(handler), ascii("getOwnPropertyDescriptor"),
           native(cjs_cycle_descriptor, "getOwnPropertyDescriptor", 2),
           DATA_PROPERTY);
    cjs_warning_prototype = proxy_create(target, handler);
  }
  return cjs_warning_prototype;
}

static tsv cjs_exports(tsv record) {
  uint64_t cache = 0;
  return tsllvm_rt_object_get(record, from_str(ascii("exports")), &cache);
}

static tsv cjs_change_cycle_prototype(tsv record, bool restore) {
  // Each lookup can run an exports getter. Keep the order used by the loader.
  tsv value = cjs_exports(record);
  if (value == TSV_EXCEPTION || !truthy(value))
    return value == TSV_EXCEPTION ? value : TSV_UNDEFINED;
  value = cjs_exports(record);
  if (value == TSV_EXCEPTION || is_proxy(value))
    return value == TSV_EXCEPTION ? value : TSV_UNDEFINED;
  value = cjs_exports(record);
  if (value == TSV_EXCEPTION)
    return value;
  tsv prototype = object_get_prototype(TSV_UNDEFINED, TSV_UNDEFINED, &value, 1,
                                       TSV_UNDEFINED);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  if (prototype != (restore ? cjs_warning_prototype : object_prototype))
    return TSV_UNDEFINED;
  if (!restore) {
    value = cjs_exports(record);
    if (value == TSV_EXCEPTION)
      return value;
    uint64_t cache = 0;
    tsv marker =
        tsllvm_rt_object_get(value, from_str(ascii("__esModule")), &cache);
    if (marker == TSV_EXCEPTION || truthy(marker))
      return marker == TSV_EXCEPTION ? marker : TSV_UNDEFINED;
  }
  value = cjs_exports(record);
  if (value == TSV_EXCEPTION)
    return value;
  tsv args[] = {value, restore ? object_prototype : cjs_cycle_prototype()};
  return object_set_prototype(TSV_UNDEFINED, TSV_UNDEFINED, args, 2,
                              TSV_UNDEFINED);
}

tsv tsllvm_rt_cjs_partial_exports(tsv record) {
  tsv status = cjs_change_cycle_prototype(record, false);
  return status == TSV_EXCEPTION ? status : cjs_exports(record);
}

tsv tsllvm_rt_cjs_restore_exports(tsv record) {
  return cjs_change_cycle_prototype(record, true);
}
