// Included by tsllvm_core_builtins.inc after primitive boxing.

static tsv object_is(tsv self, tsv receiver, const tsv *args, uint64_t n,
                     NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return from_bool(
      same_value(tsllvm_rt_arg(args, n, 0), tsllvm_rt_arg(args, n, 1)));
}

static tsv object_get_prototype(tsv self, tsv receiver, const tsv *args,
                                uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = to_object(tsllvm_rt_arg(args, n, 0));
  if (value == TSV_EXCEPTION)
    return value;
  return get_prototype(value);
}

static tsv object_set_prototype(tsv self, tsv receiver, const tsv *args,
                                uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = tsllvm_rt_arg(args, n, 0);
  tsv prototype = tsllvm_rt_arg(args, n, 1);
  if (nullish(value)) {
    type_error("Object.setPrototypeOf called on null or undefined");
    return TSV_EXCEPTION;
  }
  if (!is_object(prototype) && prototype != TSV_NULL) {
    return PROPERTY_ERROR(
        ascii("Object prototype may only be an Object or null: "),
        diagnostic_value(prototype));
  }
  tsv ordinary = TSV_UNDEFINED;
  tsv result = set_prototype_impl(value, prototype, &ordinary);
  if (result == TSV_EXCEPTION)
    return result;
  if (result == TSV_FALSE) {
    if (RT_LINKED(TSLLVM_LINK_PROXY) && ordinary == TSV_UNDEFINED)
      return proxy_falsish(PROXY_SET_PROTO, ascii("undefined"));
    if (ordinary == object_prototype)
      type_error("Immutable prototype object '#<Object>' cannot have their "
                 "prototype set");
    else if (object_storage(ordinary)->properties.nonextensible)
      type_error("#<Object> is not extensible");
    else
      type_error("Cyclic __proto__ value");
    return TSV_EXCEPTION;
  }
  return value;
}

static tsv own_matches(tsv receiver, tsv key, unsigned flags) {
  if (receiver == TSV_EXCEPTION || key == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  unsigned attributes;
  tsv found = own_descriptor(receiver, as_str(key), &attributes, NULL);
  return found == TSV_TRUE ? from_bool((attributes & flags) == flags) : found;
}

static tsv object_has_own(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv object = to_object(tsllvm_rt_arg(args, n, 0));
  if (object == TSV_EXCEPTION)
    return object;
  return own_matches(object, tsllvm_rt_property_key(tsllvm_rt_arg(args, n, 1)),
                     0);
}

static tsv object_has_own_property(tsv self, tsv receiver, const tsv *args,
                                   uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  tsv key = tsllvm_rt_property_key(tsllvm_rt_arg(args, n, 0));
  return key == TSV_EXCEPTION ? key : own_matches(to_object(receiver), key, 0);
}

static tsv object_is_enumerable(tsv self, tsv receiver, const tsv *args,
                                uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  tsv key = tsllvm_rt_property_key(tsllvm_rt_arg(args, n, 0));
  return key == TSV_EXCEPTION
             ? key
             : own_matches(to_object(receiver), key, ENUMERABLE);
}

static tsv object_is_prototype(tsv self, tsv receiver, const tsv *args,
                               uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  tsv value = tsllvm_rt_arg(args, n, 0);
  if (!is_object(value))
    return TSV_FALSE;
  receiver = to_object(receiver);
  if (receiver == TSV_EXCEPTION)
    return receiver;
  tsv p = get_prototype(value);
  for (; is_object(p); p = get_prototype(p))
    if (p == receiver)
      return TSV_TRUE;
  return p == TSV_EXCEPTION ? p : TSV_FALSE;
}

static tsv prevent_extensions_impl(tsv value, bool strict) {
  if (proxy_kind(as_object(value)->header.kind))
    return PROXY_DISPATCH(value, PREVENT_EXTENSIONS, .strict = strict);
  tsobject *obj = object_storage(value);
  if (is_typed_array(obj)) {
    tsview *view = (tsview *)obj;
    tsbuffer *buffer = view_buffer(view);
    if (buffer->variable && (!buffer->shared || view->length == UINT64_MAX))
      return TSV_FALSE;
  }
  obj->properties.nonextensible = true;
  return TSV_TRUE;
}

static tsv prevent_extensions(tsv value) {
  return prevent_extensions_impl(value, false);
}

static tsv object_prevent_extensions(tsv self, tsv receiver, const tsv *args,
                                     uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = tsllvm_rt_arg(args, n, 0);
  tsv result = is_object(value) ? prevent_extensions_impl(value, true) : TSV_TRUE;
  if (result == TSV_EXCEPTION)
    return result;
  if (result == TSV_FALSE) {
    type_error("Cannot prevent extensions");
    return TSV_EXCEPTION;
  }
  return value;
}

static tsv is_extensible(tsv value) {
  if (!is_object(value))
    return TSV_FALSE;
  if (proxy_kind(as_object(value)->header.kind))
    return PROXY_DISPATCH(value, IS_EXTENSIBLE, 0);
  return from_bool(!object_storage(value)->properties.nonextensible);
}

static tsv object_is_extensible(tsv self, tsv receiver, const tsv *args,
                                uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = tsllvm_rt_arg(args, n, 0);
  return is_extensible(value);
}

static unsigned integrity_mask(unsigned flags, bool frozen) {
  return CONFIGURABLE | (frozen && !(flags & ACCESSOR) ? WRITABLE : 0);
}

static tsv set_integrity(tsv value, bool frozen) {
  if (!is_object(value))
    return value;
  tsv locked = prevent_extensions_impl(value, true);
  if (locked == TSV_EXCEPTION)
    return locked;
  if (locked == TSV_FALSE) {
    type_error("Cannot prevent extensions");
    return TSV_EXCEPTION;
  }
  tsobject *obj = as_object(value);
  bool typed = is_typed_array(obj);
  tskeylist list;
  // Node updates named descriptors on a TypedArray before rejecting a
  // nonempty view. Its indexed descriptors remain unchanged.
  if (typed)
    list.keys = ordered_keys_limited(obj, false, &list.count, 0);
  else if (!own_property_keys(value, &list))
    return TSV_EXCEPTION;
  tsv result = value;
  for (uint32_t i = 0; i < list.count; i++) {
    tsstr *key = list.keys[i].key;
    unsigned mask = CONFIGURABLE;
    if (frozen) {
      unsigned flags;
      requested_descriptor desc;
      tsv found = own_descriptor(value, key, &flags, &desc);
      if (found == TSV_EXCEPTION) {
        result = found;
        break;
      }
      if (found == TSV_FALSE)
        continue;
      mask = integrity_mask(flags, true);
    }
    if (define_own_or_throw(value, key,
                            (requested_descriptor){.present = mask}) ==
        TSV_EXCEPTION) {
      result = TSV_EXCEPTION;
      break;
    }
  }
  free(list.keys);
  if (result != TSV_EXCEPTION && typed && typed_array_length((tsview *)obj)) {
    type_error(frozen ? "Cannot freeze array buffer views with elements"
                      : "Cannot seal array buffer views with elements");
    return TSV_EXCEPTION;
  }
  return result;
}

static tsv test_integrity(tsv value, bool frozen) {
  if (!is_object(value))
    return TSV_TRUE;
  tsv extensible = is_extensible(value);
  if (extensible != TSV_FALSE)
    return extensible == TSV_EXCEPTION ? extensible : TSV_FALSE;
  tskeylist list;
  tsobject *obj = as_object(value);
  if (is_typed_array(obj)) {
    if (frozen && typed_array_length((tsview *)obj))
      return TSV_FALSE;
    list.keys = ordered_keys_limited(obj, false, &list.count, 0);
  } else if (!own_property_keys(value, &list)) {
    return TSV_EXCEPTION;
  }
  tsv result = TSV_TRUE;
  for (uint32_t i = 0; i < list.count; i++) {
    unsigned flags;
    requested_descriptor desc;
    tsv found = own_descriptor(value, list.keys[i].key, &flags, &desc);
    if (found == TSV_EXCEPTION ||
        (found == TSV_TRUE && (flags & integrity_mask(flags, frozen)))) {
      result = found == TSV_EXCEPTION ? found : TSV_FALSE;
      break;
    }
  }
  free(list.keys);
  return result;
}

#define INTEGRITY_METHOD(name, operation, frozen)                              \
  static tsv object_##name(tsv self, tsv receiver, const tsv *args,            \
                           uint64_t n, NATIVE_NEW_TARGET) {                    \
    (void)self;                                                                \
    (void)receiver;                                                            \
    return operation(tsllvm_rt_arg(args, n, 0), frozen);                       \
  }
INTEGRITY_METHOD(freeze, set_integrity, true)
INTEGRITY_METHOD(seal, set_integrity, false)
INTEGRITY_METHOD(is_frozen, test_integrity, true)
INTEGRITY_METHOD(is_sealed, test_integrity, false)
#undef INTEGRITY_METHOD

static bool read_descriptor(tsv value, requested_descriptor *desc) {
  if (!is_object(value)) {
    PROPERTY_ERROR(ascii("Property description must be an object: "),
                   diagnostic_value(value));
    return false;
  }
  *desc = (requested_descriptor){
      .value = TSV_UNDEFINED, .get = TSV_UNDEFINED, .set = TSV_UNDEFINED};
  static const char *keys[] = {"enumerable", "configurable", "value",
                               "writable",   "get",          "set"};
  static const unsigned bits[] = {ENUMERABLE, CONFIGURABLE, HAS_VALUE,
                                  WRITABLE,   HAS_GET,      HAS_SET};
  for (unsigned i = 0; i < sizeof bits / sizeof *bits; i++) {
    tsstr *key = ascii(keys[i]);
    tsv exists = has_property(value, key);
    if (exists == TSV_EXCEPTION)
      return false;
    if (exists == TSV_FALSE)
      continue;
    tsv entry = get_property(value, key);
    if (entry == TSV_EXCEPTION)
      return false;
    unsigned bit = bits[i];
    desc->present |= bit;
    if (bit == HAS_VALUE) {
      desc->value = entry;
    } else if (bit & (HAS_GET | HAS_SET)) {
      if (entry != TSV_UNDEFINED && !is_function(entry)) {
        tsstr *label = diagnostic_value(entry);
        PROPERTY_ERROR(ascii(bit == HAS_GET ? "Getter must be a function: "
                                            : "Setter must be a function: "),
                       label);
        return false;
      }
      if (bit == HAS_GET)
        desc->get = entry;
      else
        desc->set = entry;
    } else if (truthy(entry)) {
      desc->flags |= bit;
    }
  }
  if ((desc->present & (HAS_GET | HAS_SET)) &&
      (desc->present & (HAS_VALUE | WRITABLE))) {
    type_error("Invalid property descriptor. Cannot both specify accessors and "
               "a value or writable attribute, #<Object>");
    return false;
  }
  return true;
}

static tsv object_define_property(tsv self, tsv receiver, const tsv *args,
                                  uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = tsllvm_rt_arg(args, n, 0);
  if (!is_object(value)) {
    type_error("Object.defineProperty called on non-object");
    return TSV_EXCEPTION;
  }
  tsv key = tsllvm_rt_property_key(tsllvm_rt_arg(args, n, 1));
  requested_descriptor desc;
  if (key == TSV_EXCEPTION ||
      !read_descriptor(tsllvm_rt_arg(args, n, 2), &desc))
    return TSV_EXCEPTION;
  return define_own_or_throw(value, as_str(key), desc);
}

static tsv from_descriptor(requested_descriptor desc) {
  tsv descriptor = tsllvm_rt_object_new();
  tsobject *out = as_object(descriptor);
  if (desc.present & HAS_VALUE)
    define(out, ascii("value"), desc.value, DATA_PROPERTY);
  if (desc.present & WRITABLE)
    define(out, ascii("writable"), from_bool(desc.flags & WRITABLE),
           DATA_PROPERTY);
  if (desc.present & HAS_GET)
    define(out, ascii("get"), desc.get, DATA_PROPERTY);
  if (desc.present & HAS_SET)
    define(out, ascii("set"), desc.set, DATA_PROPERTY);
  if (desc.present & ENUMERABLE)
    define(out, ascii("enumerable"), from_bool(desc.flags & ENUMERABLE),
           DATA_PROPERTY);
  if (desc.present & CONFIGURABLE)
    define(out, ascii("configurable"), from_bool(desc.flags & CONFIGURABLE),
           DATA_PROPERTY);
  return descriptor;
}

static tsv get_own_property_descriptor(tsv value, tsstr *key) {
  requested_descriptor desc;
  tsv found = own_descriptor(value, key, NULL, &desc);
  if (found == TSV_TRUE)
    return from_descriptor(desc);
  return found == TSV_FALSE ? TSV_UNDEFINED : found;
}

static tsv object_descriptor(tsv self, tsv receiver, const tsv *args,
                             uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = to_object(tsllvm_rt_arg(args, n, 0));
  if (value == TSV_EXCEPTION)
    return value;
  tsv key = tsllvm_rt_property_key(tsllvm_rt_arg(args, n, 1));
  if (key == TSV_EXCEPTION)
    return key;
  return get_own_property_descriptor(value, as_str(key));
}

static tsv object_descriptors(tsv self, tsv receiver, const tsv *args,
                              uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = to_object(tsllvm_rt_arg(args, n, 0));
  if (value == TSV_EXCEPTION)
    return value;
  tskeylist list;
  if (!own_property_keys(value, &list))
    return TSV_EXCEPTION;
  tsv result = tsllvm_rt_object_new();
  for (uint32_t i = 0; i < list.count; i++) {
    tsstr *key = list.keys[i].key;
    tsv descriptor = get_own_property_descriptor(value, key);
    if (descriptor == TSV_EXCEPTION) {
      result = TSV_EXCEPTION;
      break;
    }
    if (descriptor != TSV_UNDEFINED)
      define(as_object(result), key, descriptor, DATA_PROPERTY);
  }
  free(list.keys);
  return result;
}

static tsv define_properties(tsv out, tsv properties) {
  properties = to_object(properties);
  if (properties == TSV_EXCEPTION)
    return properties;
  tskeylist list;
  if (!own_property_keys(properties, &list))
    return TSV_EXCEPTION;
  requested_descriptor *requests =
      list.count ? xrealloc(NULL, list.count * sizeof *requests) : NULL;
  uint32_t used = 0;
  for (uint32_t i = 0; i < list.count; i++) {
    tsstr *key = list.keys[i].key;
    unsigned flags;
    tsv found = own_descriptor(properties, key, &flags, NULL);
    if (found == TSV_FALSE || (found == TSV_TRUE && !(flags & ENUMERABLE)))
      continue;
    tsv descriptor = found == TSV_EXCEPTION ? found : get_property(properties, key);
    if (descriptor == TSV_EXCEPTION ||
        !read_descriptor(descriptor, &requests[used])) {
      out = TSV_EXCEPTION;
      break;
    }
    list.keys[used++].key = key;
  }
  if (out != TSV_EXCEPTION) {
    for (uint32_t i = 0; i < used; i++)
      if (define_own_or_throw(out, list.keys[i].key, requests[i]) ==
          TSV_EXCEPTION) {
        out = TSV_EXCEPTION;
        break;
      }
  }
  free(list.keys);
  free(requests);
  return out;
}

static tsv object_define_properties(tsv self, tsv receiver, const tsv *args,
                                    uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = tsllvm_rt_arg(args, n, 0);
  if (!is_object(value)) {
    type_error("Object.defineProperties called on non-object");
    return TSV_EXCEPTION;
  }
  return define_properties(value, tsllvm_rt_arg(args, n, 1));
}

static tsv object_create(tsv self, tsv receiver, const tsv *args, uint64_t n,
                         NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv prototype = tsllvm_rt_arg(args, n, 0);
  if (!is_object(prototype) && prototype != TSV_NULL) {
    return PROPERTY_ERROR(
        ascii("Object prototype may only be an Object or null: "),
        diagnostic_value(prototype));
  }
  tsv out = object_new(prototype, TSV_HEAP_OBJECT);
  tsv properties = tsllvm_rt_arg(args, n, 1);
  if (properties == TSV_UNDEFINED)
    return out;
  return define_properties(out, properties);
}

static tsv object_assign(tsv self, tsv receiver, const tsv *args, uint64_t n,
                         NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv out = to_object(tsllvm_rt_arg(args, n, 0));
  if (out == TSV_EXCEPTION)
    return out;
  for (uint64_t i = 1; i < n; i++) {
    if (nullish(args[i]))
      continue;
    tsv value = to_object(args[i]);
    tskeylist list;
    if (!own_property_keys(value, &list))
      return TSV_EXCEPTION;
    for (uint32_t j = 0; j < list.count; j++) {
      tsstr *key = list.keys[j].key;
      unsigned flags;
      tsv found = own_descriptor(value, key, &flags, NULL);
      if (found == TSV_FALSE || (found == TSV_TRUE && !(flags & ENUMERABLE)))
        continue;
      tsv data = found == TSV_EXCEPTION ? found : get_property(value, key);
      if (data == TSV_EXCEPTION ||
          tsllvm_rt_object_set(out, from_key(key), data, true) ==
              TSV_EXCEPTION) {
        free(list.keys);
        return TSV_EXCEPTION;
      }
    }
    free(list.keys);
  }
  return out;
}
