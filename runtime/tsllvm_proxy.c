// Proxy exotic internal methods (ECMA-262 §10.5).
bool tsllvm_rt_proxy_enabled = true;

static const char *const proxy_operations[] = {
    [PROXY_GET_PROTO] = "getPrototypeOf",
    [PROXY_SET_PROTO] = "setPrototypeOf",
    [PROXY_IS_EXTENSIBLE] = "isExtensible",
    [PROXY_PREVENT_EXTENSIONS] = "preventExtensions",
    [PROXY_GET_OWN] = "getOwnPropertyDescriptor",
    [PROXY_DEFINE] = "defineProperty",
    [PROXY_HAS] = "has",
    [PROXY_GET] = "get",
    [PROXY_SET] = "set",
    [PROXY_DELETE] = "deleteProperty",
    [PROXY_KEYS] = "ownKeys",
    [PROXY_APPLY] = "apply",
    [PROXY_CONSTRUCT] = "construct",
};

static tsv proxy_revoked_error(const char *operation) {
  return PROPERTY_ERROR(ascii("Cannot perform '"), ascii(operation),
                        ascii("' on a proxy that has been revoked"));
}

#define PROXY_ERROR(operation, ...)                                            \
  PROPERTY_ERROR(ascii("'"), ascii(proxy_operations[operation]),               \
                 ascii("' on proxy: "), __VA_ARGS__)

static tsv proxy_falsish(tsproxy_operation operation, tsstr *key) {
  if (!key)
    return PROXY_ERROR(operation, ascii("trap returned falsish"));
  return PROXY_ERROR(operation, ascii("trap returned falsish for property '"),
                     key, ascii("'"));
}

static tsv proxy_forward(tsv target, tsproxy_operation operation,
                         const tsproxy_request *request) {
  switch (operation) {
  case PROXY_GET_PROTO:
    return get_prototype(target);
  case PROXY_SET_PROTO:
    return set_prototype_impl(target, request->data, request->out);
  case PROXY_IS_EXTENSIBLE:
    return is_extensible(target);
  case PROXY_PREVENT_EXTENSIONS:
    return prevent_extensions_impl(target, request->strict);
  case PROXY_GET_OWN:
    return own_descriptor(target, request->key, NULL, request->out);
  case PROXY_DEFINE:
    *(define_result *)request->out =
        define_own_property(target, request->key, *request->descriptor);
    return TSV_UNDEFINED;
  case PROXY_HAS:
    return has_property(target, request->key);
  case PROXY_GET:
    return get_object_property(target, request->key, request->receiver, NULL);
  case PROXY_SET:
    return set_property(target, request->receiver, request->key, request->data,
                        request->strict);
  case PROXY_DELETE:
    return delete_property_impl(target, request->key, request->strict);
  case PROXY_KEYS:
    return own_property_keys(target, request->out) ? TSV_TRUE : TSV_EXCEPTION;
  case PROXY_APPLY:
    return call_js(target, request->receiver, request->args, request->count);
  case PROXY_CONSTRUCT:
    return construct(target, request->receiver, request->args, request->count);
  }
  abort();
}

static tsv proxy_prototype_result(tsv target, tsproxy_operation operation,
                                  tsv result, tsv prototype) {
  if (operation == PROXY_GET_PROTO && result != TSV_NULL && !is_object(result))
    return PROXY_ERROR(operation,
                       ascii("trap returned neither object nor null"));
  if (operation == PROXY_SET_PROTO && !truthy(result))
    return TSV_FALSE;
  tsv extensible = is_extensible(target);
  if (extensible == TSV_EXCEPTION)
    return extensible;
  if (extensible == TSV_FALSE) {
    tsv actual = get_prototype(target);
    if (actual == TSV_EXCEPTION)
      return actual;
    if (actual != (operation == PROXY_GET_PROTO ? result : prototype))
      return PROXY_ERROR(
          operation,
          ascii(operation == PROXY_GET_PROTO
                    ? "proxy target is non-extensible but the trap did not "
                      "return its actual prototype"
                    : "trap returned truish for setting a new prototype on the "
                      "non-extensible proxy target"));
  }
  return operation == PROXY_GET_PROTO ? result : TSV_TRUE;
}

static tsv proxy_extensibility_result(tsv target, tsproxy_operation operation,
                                      tsv result) {
  tsv reported = from_bool(truthy(result));
  if (operation == PROXY_PREVENT_EXTENSIONS && reported == TSV_FALSE)
    return reported;
  tsv actual = is_extensible(target);
  if (actual == TSV_EXCEPTION)
    return actual;
  if (operation == PROXY_IS_EXTENSIBLE && reported != actual)
    return PROXY_ERROR(operation,
                       ascii("trap result does not reflect extensibility of "
                             "proxy target (which is '"),
                       ascii(actual == TSV_TRUE ? "true" : "false"),
                       ascii("')"));
  if (operation == PROXY_PREVENT_EXTENSIONS && actual == TSV_TRUE)
    return PROXY_ERROR(
        operation,
        ascii("trap returned truish but the proxy target is extensible"));
  return reported;
}

static tsv proxy_get_own_result(tsv target, tsstr *key, tsv result,
                                requested_descriptor *out) {
  if (result != TSV_UNDEFINED && !is_object(result))
    return PROXY_ERROR(
        PROXY_GET_OWN,
        ascii("trap returned neither object nor undefined for property '"), key,
        ascii("'"));
  requested_descriptor current;
  tsv found = own_descriptor(target, key, NULL, &current);
  if (found == TSV_EXCEPTION)
    return found;
  if (result == TSV_UNDEFINED) {
    if (found == TSV_FALSE)
      return TSV_FALSE;
    if (!(current.flags & CONFIGURABLE))
      return PROXY_ERROR(
          PROXY_GET_OWN, ascii("trap returned undefined for property '"), key,
          ascii("' which is non-configurable in the proxy target"));
    tsv extensible = is_extensible(target);
    if (extensible == TSV_FALSE)
      return PROXY_ERROR(
          PROXY_GET_OWN, ascii("trap returned undefined for property '"), key,
          ascii("' which exists in the non-extensible proxy target"));
    return extensible == TSV_EXCEPTION ? extensible : TSV_FALSE;
  }

  tsv extensible = is_extensible(target);
  if (extensible == TSV_EXCEPTION || !read_descriptor(result, out))
    return TSV_EXCEPTION;
  out->present |= ENUMERABLE | CONFIGURABLE;
  out->present |= (out->present & (HAS_GET | HAS_SET)) ? HAS_GET | HAS_SET
                                                       : HAS_VALUE | WRITABLE;
  if (found == TSV_TRUE ? !compatible_descriptor(current, *out)
                        : extensible == TSV_FALSE)
    return PROXY_ERROR(PROXY_GET_OWN,
                       ascii("trap returned descriptor for property '"), key,
                       ascii("' that is incompatible with the existing "
                             "property in the proxy target"));
  if (!(out->flags & CONFIGURABLE)) {
    if (found == TSV_FALSE || (current.flags & CONFIGURABLE))
      return PROXY_ERROR(
          PROXY_GET_OWN,
          ascii("trap reported non-configurability for property '"), key,
          ascii("' which is either non-existent or configurable in the proxy "
                "target"));
    if ((current.flags & WRITABLE) && !(out->flags & WRITABLE))
      return PROXY_ERROR(
          PROXY_GET_OWN,
          ascii(
              "trap reported non-configurable and non-writable for property '"),
          key,
          ascii("' which is non-configurable, writable in the proxy target"));
  }
  return TSV_TRUE;
}

static tsv proxy_define_result(tsv target, tsstr *key, tsv result,
                               requested_descriptor desc) {
  if (!truthy(result))
    return TSV_FALSE;
  requested_descriptor current;
  tsv found = own_descriptor(target, key, NULL, &current);
  if (found == TSV_EXCEPTION)
    return found;
  tsv extensible = is_extensible(target);
  if (extensible == TSV_EXCEPTION)
    return extensible;
  bool fixed = (desc.present & CONFIGURABLE) && !(desc.flags & CONFIGURABLE);
  if (found == TSV_FALSE && extensible == TSV_FALSE)
    return PROXY_ERROR(PROXY_DEFINE,
                       ascii("trap returned truish for adding property '"), key,
                       ascii("'  to the non-extensible proxy target"));
  if (found == TSV_TRUE && !compatible_descriptor(current, desc))
    return PROXY_ERROR(PROXY_DEFINE,
                       ascii("trap returned truish for adding property '"), key,
                       ascii("'  that is incompatible with the existing "
                             "property in the proxy target"));
  if (fixed && (found == TSV_FALSE || (current.flags & CONFIGURABLE)))
    return PROXY_ERROR(
        PROXY_DEFINE,
        ascii("trap returned truish for defining non-configurable property '"),
        key,
        ascii("' which is either non-existent or configurable in the proxy "
              "target"));
  if (found == TSV_TRUE && !(current.flags & CONFIGURABLE) &&
      (current.flags & WRITABLE) && (desc.present & WRITABLE) &&
      !(desc.flags & WRITABLE))
    return PROXY_ERROR(
        PROXY_DEFINE,
        ascii("trap returned truish for defining non-configurable property '"),
        key,
        ascii("' which cannot be non-writable, unless there exists a "
              "corresponding non-configurable, non-writable own property of "
              "the target object."));
  return TSV_TRUE;
}

static tsv proxy_presence_result(tsv target, tsproxy_operation operation,
                                 tsstr *key, tsv result) {
  tsv reported = from_bool(truthy(result));
  bool has = operation == PROXY_HAS;
  if (reported == (has ? TSV_TRUE : TSV_FALSE))
    return reported;
  unsigned flags;
  requested_descriptor current;
  tsv found = own_descriptor(target, key, &flags, &current);
  if (found != TSV_TRUE)
    return found == TSV_EXCEPTION ? found : reported;
  if (!(flags & CONFIGURABLE))
    return PROXY_ERROR(
        operation,
        ascii(has ? "trap returned falsish for property '"
                  : "trap returned truish for property '"),
        key,
        ascii(has ? "' which exists in the proxy target as non-configurable"
                  : "' which is non-configurable in the proxy target"));
  tsv extensible = is_extensible(target);
  if (extensible == TSV_FALSE)
    return PROXY_ERROR(operation,
                       ascii(has ? "trap returned falsish for property '"
                                 : "trap returned truish for property '"),
                       key,
                       ascii(has ? "' but the proxy target is not extensible"
                                 : "' but the proxy target is non-extensible"));
  return extensible == TSV_EXCEPTION ? extensible : reported;
}

static tsv proxy_access_result(tsv target, tsproxy_operation operation,
                               tsstr *key, tsv data, tsv result, bool strict) {
  bool set = operation == PROXY_SET;
  if (set && !truthy(result))
    return strict ? proxy_falsish(operation, key) : TSV_FALSE;
  requested_descriptor current;
  tsv found = own_descriptor(target, key, NULL, &current);
  if (found == TSV_EXCEPTION)
    return found;
  if (found == TSV_TRUE && !(current.flags & CONFIGURABLE)) {
    if ((current.present & HAS_VALUE) && !(current.flags & WRITABLE) &&
        !same_value(current.value, set ? data : result)) {
      if (set)
        return PROXY_ERROR(
            operation, ascii("trap returned truish for property '"), key,
            ascii("' which exists in the proxy target as a non-configurable "
                  "and non-writable data property with a different value"));
      return PROXY_ERROR(operation, ascii("property '"), key,
                         ascii("' is a read-only and non-configurable data "
                               "property on the proxy target but the proxy did "
                               "not return its actual value (expected '"),
                         diagnostic_value(current.value), ascii("' but got '"),
                         diagnostic_value(result), ascii("')"));
    }
    if ((current.present & HAS_GET) &&
        (set ? current.set == TSV_UNDEFINED
             : current.get == TSV_UNDEFINED && result != TSV_UNDEFINED)) {
      if (set)
        return PROXY_ERROR(
            operation, ascii("trap returned truish for property '"), key,
            ascii("' which exists in the proxy target as a non-configurable "
                  "and non-writable accessor property without a setter"));
      return PROXY_ERROR(
          operation, ascii("property '"), key,
          ascii("' is a non-configurable accessor property on the proxy target "
                "and does not have a getter function, but the trap did not "
                "return 'undefined' (got '"),
          diagnostic_value(result), ascii("')"));
    }
  }
  return set ? TSV_TRUE : result;
}

static uint32_t *proxy_key_slot(uint32_t *table, size_t mask,
                                const tsorderedkey *keys, tsstr *key) {
  size_t slot = key_hash(key) & mask;
  while (table[slot] && !str_eq(keys[table[slot] - 1].key, key))
    slot = (slot + 1) & mask;
  return &table[slot];
}

static tsv proxy_check_keys(tsv target, tskeylist reported) {
  size_t capacity = 1;
  while (capacity <= (size_t)reported.count * 2)
    capacity *= 2;
  uint32_t *table = calloc(capacity, sizeof *table);
  if (!table)
    fatal("out of memory");
  tsv result = TSV_EXCEPTION;
  for (uint32_t i = 0; i < reported.count; ++i) {
    uint32_t *slot = proxy_key_slot(table, capacity - 1, reported.keys,
                                    reported.keys[i].key);
    if (*slot) {
      PROXY_ERROR(PROXY_KEYS, ascii("trap returned duplicate entries"));
      goto done;
    }
    *slot = i + 1;
  }
  tsv extensible = is_extensible(target);
  tskeylist actual;
  if (extensible == TSV_EXCEPTION || !own_property_keys(target, &actual))
    goto done;

  uint32_t required = 0;
  tsstr *missing_fixed = NULL, *missing_configurable = NULL;
  for (uint32_t i = 0; i < actual.count; ++i) {
    tsstr *key = actual.keys[i].key;
    unsigned flags;
    requested_descriptor current;
    tsv found = own_descriptor(target, key, &flags, &current);
    if (found == TSV_EXCEPTION) {
      free(actual.keys);
      goto done;
    }
    bool fixed = found == TSV_TRUE && !(flags & CONFIGURABLE);
    if (fixed || extensible == TSV_FALSE) {
      ++required;
      if (!*proxy_key_slot(table, capacity - 1, reported.keys, key)) {
        tsstr **missing = fixed ? &missing_fixed : &missing_configurable;
        if (!*missing)
          *missing = key;
      }
    }
  }
  free(actual.keys);
  tsstr *missing = missing_fixed ? missing_fixed : missing_configurable;
  if (missing)
    PROXY_ERROR(PROXY_KEYS, ascii("trap result did not include '"), missing,
                ascii("'"));
  else if (extensible == TSV_FALSE && reported.count != required)
    PROXY_ERROR(
        PROXY_KEYS,
        ascii("trap returned extra keys but proxy target is non-extensible"));
  else
    result = TSV_TRUE;

done:
  free(table);
  return result;
}

static tsv proxy_keys_result(tsv target, tsv result, tskeylist *out) {
  if (!is_object(result)) {
    type_error("CreateListFromArrayLike called on non-object");
    return TSV_EXCEPTION;
  }
  uint64_t count;
  if (!array_length_of(result, &count, NULL))
    return TSV_EXCEPTION;
  if (count > 128 * 1024 * 1024)
    return invalid_array_length();
  tsorderedkey *keys = count ? xrealloc(NULL, count * sizeof *keys) : NULL;
  for (uint64_t i = 0; i < count; ++i) {
    tsv value = get_property(result, num_to_str((double)i));
    if (!is_str(value) && !is_symbol(value)) {
      free(keys);
      return value == TSV_EXCEPTION
                 ? value
                 : PROPERTY_ERROR(diagnostic_value(value),
                                  ascii(" is not a valid property name"));
    }
    keys[i] = (tsorderedkey){.key = as_str(value)};
  }
  tskeylist list = {keys, (uint32_t)count};
  if (proxy_check_keys(target, list) == TSV_EXCEPTION) {
    free(keys);
    return TSV_EXCEPTION;
  }
  *out = list;
  return TSV_TRUE;
}

static tsv proxy_dispatch_impl(tsv proxy, tsproxy_operation operation,
                               tsproxy_request request) {
  if (operation == PROXY_DEFINE)
    *(define_result *)request.out = DEFINE_ABRUPT;
  // Snapshot both slots *before* looking up the trap. That lookup can revoke
  // this proxy, including while it runs a handler getter.
  tsv handler = *proxy_handler_slot(proxy);
  tsv target = *proxy_target_slot(proxy);
  const char *name = proxy_operations[operation];
  if (handler == TSV_NULL)
    return proxy_revoked_error(name);
  tsv trap = get_property(handler, ascii(name));
  if (trap == TSV_EXCEPTION)
    return trap;
  if (nullish(trap))
    return proxy_forward(target, operation, &request);
  if (!is_function(trap))
    return PROPERTY_ERROR(
        ascii("'"), call_diagnostic_value(trap),
        ascii("' returned for property '"), ascii(name), ascii("' of object '"),
        call_diagnostic_value(handler), ascii("' is not a function"));

  tsv args[4] = {target};
  uint64_t count = 1;
  if (request.key)
    args[count++] = from_key(request.key);
  switch (operation) {
  case PROXY_SET_PROTO:
    args[count++] = request.data;
    break;
  case PROXY_GET:
    args[count++] = request.receiver;
    break;
  case PROXY_SET:
    args[count++] = request.data;
    args[count++] = request.receiver;
    break;
  case PROXY_DEFINE:
    args[count++] = from_descriptor(*request.descriptor);
    break;
  case PROXY_APPLY:
  case PROXY_CONSTRUCT: {
    tsv list = tsllvm_rt_array_new();
    for (uint64_t i = 0; i < request.count; ++i)
      if (!create_element(list, i, request.args[i]))
        return TSV_EXCEPTION;
    if (operation == PROXY_APPLY)
      args[count++] = request.receiver;
    args[count++] = list;
    if (operation == PROXY_CONSTRUCT)
      args[count++] = request.receiver;
    break;
  }
  default:
    break;
  }

  tsv result = call_js(trap, handler, args, count);
  if (result == TSV_EXCEPTION)
    return result;
  switch (operation) {
  case PROXY_GET_PROTO:
  case PROXY_SET_PROTO:
    return proxy_prototype_result(target, operation, result, request.data);
  case PROXY_PREVENT_EXTENSIONS:
    if (request.strict && !truthy(result))
      return proxy_falsish(operation, NULL);
    /* fall through */
  case PROXY_IS_EXTENSIBLE:
    return proxy_extensibility_result(target, operation, result);
  case PROXY_GET_OWN:
    return proxy_get_own_result(target, request.key, result, request.out);
  case PROXY_DEFINE:
    result =
        proxy_define_result(target, request.key, result, *request.descriptor);
    *(define_result *)request.out = result == TSV_TRUE ? DEFINE_OK
                                    : result == TSV_FALSE
                                        ? DEFINE_PROXY_REJECTED
                                        : DEFINE_ABRUPT;
    return result;
  case PROXY_DELETE:
    if (request.strict && !truthy(result))
      return proxy_falsish(operation, request.key);
    /* fall through */
  case PROXY_HAS:
    return proxy_presence_result(target, operation, request.key, result);
  case PROXY_GET:
  case PROXY_SET:
    return proxy_access_result(target, operation, request.key, request.data,
                               result, request.strict);
  case PROXY_KEYS:
    return proxy_keys_result(target, result, request.out);
  case PROXY_APPLY:
    return result;
  case PROXY_CONSTRUCT:
    return is_object(result)
               ? result
               : PROXY_ERROR(operation, ascii("trap returned non-object ('"),
                             diagnostic_value(result), ascii("')"));
  }
  abort();
}

static RT_COLD tsv proxy_dispatch(tsv proxy, tsproxy_operation operation,
                                  tsproxy_request request) {
  static _Thread_local unsigned depth;
  if (depth >= 1024) {
    if (operation == PROXY_DEFINE)
      *(define_result *)request.out = DEFINE_ABRUPT;
    static const char message[] = "Maximum call stack size exceeded";
    tsllvm_rt_throw_error("RangeError", 10, message, sizeof message - 1);
    return TSV_EXCEPTION;
  }
  ++depth;
  tsv result = proxy_dispatch_impl(proxy, operation, request);
  --depth;
  return result;
}

static tsv proxy_invoke(tsv self, tsv receiver, const tsv *args, uint64_t count,
                        tsv new_target) {
  return new_target == TSV_UNDEFINED
             ? PROXY_DISPATCH(self, APPLY, .receiver = receiver, .args = args,
                              .count = count)
             : PROXY_DISPATCH(self, CONSTRUCT, .receiver = new_target,
                              .args = args, .count = count);
}

static tsv proxy_create(tsv target, tsv handler) {
  if (!is_object(target) || !is_object(handler)) {
    type_error("Cannot create proxy with a non-object as target or handler");
    return TSV_EXCEPTION;
  }
  tsv proxy;
  if (is_function(target)) {
    proxy = tsllvm_rt_closure(proxy_invoke, from_str(empty_string()),
                              from_str(ascii("function () { [native code] }")),
                              0, 0, 2);
    tsfunction *fn = as_function(proxy);
    fn->object.header.kind = TSV_HEAP_CALLABLE_PROXY;
    fn->construct = is_constructor(target) ? proxy_invoke : NULL;
  } else {
    tsproxy *object = heap_alloc(sizeof *object);
    *object = (tsproxy){.object.header.kind = TSV_HEAP_PROXY};
    proxy = (uintptr_t)object;
#if !TSV_USE_JSC
    proxy |= TSV_NANBOX_OBJECT;
#endif
  }
  *proxy_target_slot(proxy) = target;
  *proxy_handler_slot(proxy) = handler;
  return proxy;
}

static tsv proxy_constructor(tsv self, tsv receiver, const tsv *args,
                             uint64_t count, tsv new_target) {
  (void)self;
  (void)receiver;
  if (new_target == TSV_UNDEFINED) {
    type_error("Constructor Proxy requires 'new'");
    return TSV_EXCEPTION;
  }
  return proxy_create(tsllvm_rt_arg(args, count, 0),
                      tsllvm_rt_arg(args, count, 1));
}

static tsv proxy_revoke(tsv self, tsv receiver, const tsv *args, uint64_t count,
                        NATIVE_NEW_TARGET) {
  (void)receiver;
  (void)args;
  (void)count;
  tsv *cell = &capture_slot(self, 0)->value;
  tsv proxy = *cell;
  if (proxy != TSV_NULL) {
    *cell = TSV_NULL;
    *proxy_target_slot(proxy) = TSV_NULL;
    *proxy_handler_slot(proxy) = TSV_NULL;
  }
  return TSV_UNDEFINED;
}

static tsv proxy_revocable(tsv self, tsv receiver, const tsv *args,
                           uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv proxy = proxy_create(tsllvm_rt_arg(args, count, 0),
                           tsllvm_rt_arg(args, count, 1));
  if (proxy == TSV_EXCEPTION)
    return proxy;
  tsv revoke = tsllvm_rt_closure(
      proxy_revoke, from_str(empty_string()),
      from_str(ascii("function () { [native code] }")), 0, 0, 1);
  tsllvm_rt_capture_set_value(revoke, 0, proxy);
  tsv result = tsllvm_rt_object_new();
  define(as_object(result), ascii("proxy"), proxy, DATA_PROPERTY);
  define(as_object(result), ascii("revoke"), revoke, DATA_PROPERTY);
  return result;
}
