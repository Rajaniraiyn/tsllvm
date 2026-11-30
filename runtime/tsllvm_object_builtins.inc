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
  if (!set_prototype(value, prototype)) {
    if (value == object_prototype)
      type_error("Immutable prototype object '#<Object>' cannot have their "
                 "prototype set");
    else if (object_storage(value)->properties.nonextensible)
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
  tsobject *obj = object_storage(receiver);
  uint64_t slot = own_slot(obj, as_str(key));
  return from_bool(slot != MISSING_SLOT &&
                   (slot_flags(obj, slot) & flags) == flags);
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
  for (tsv p = object_storage(value)->properties.prototype; is_object(p);
       p = object_storage(p)->properties.prototype)
    if (p == receiver)
      return TSV_TRUE;
  return TSV_FALSE;
}

static bool prevent_extensions(tsv value) {
  tsobject *obj = object_storage(value);
  if (is_typed_array(obj)) {
    tsview *view = (tsview *)obj;
    tsbuffer *buffer = view_buffer(view);
    if (buffer->variable && (!buffer->shared || view->length == UINT64_MAX))
      return false;
  }
  obj->properties.nonextensible = true;
  return true;
}

static tsv object_prevent_extensions(tsv self, tsv receiver, const tsv *args,
                                     uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = tsllvm_rt_arg(args, n, 0);
  if (is_object(value) && !prevent_extensions(value)) {
    type_error("Cannot prevent extensions");
    return TSV_EXCEPTION;
  }
  return value;
}

static bool is_extensible(tsv value) {
  return is_object(value) && !object_storage(value)->properties.nonextensible;
}

static tsv object_is_extensible(tsv self, tsv receiver, const tsv *args,
                                uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = tsllvm_rt_arg(args, n, 0);
  return from_bool(is_extensible(value));
}

static unsigned integrity_mask(unsigned flags, bool frozen) {
  return CONFIGURABLE | (frozen && !(flags & ACCESSOR) ? WRITABLE : 0);
}

static unsigned descriptor_flags(tsobject *obj, uint64_t slot) {
  unsigned flags = slot_flags(obj, slot);
  if (obj->properties.module_namespace && (flags & ACCESSOR))
    return (flags & ENUMERABLE) | WRITABLE;
  return flags;
}

static tsv set_integrity(tsv value, bool frozen) {
  if (!is_object(value))
    return value;
  tsobject *obj = object_storage(value);
  if (!prevent_extensions(value)) {
    type_error("Cannot prevent extensions");
    return TSV_EXCEPTION;
  }
  uint32_t count;
  // Node updates named descriptors on a TypedArray before rejecting a
  // nonempty view. Its indexed descriptors remain unchanged.
  tsorderedkey *keys = ordered_keys_limited(obj, false, &count, 0);
  for (uint32_t i = 0; i < count; i++) {
    tsstr *key = keys[i].key;
    uint64_t slot = own_slot(obj, key);
    unsigned flags = descriptor_flags(obj, slot);
    unsigned mask = integrity_mask(flags, frozen);
    if ((flags & mask) &&
        define_own_or_throw(value, key,
                            (requested_descriptor){.present = mask}) ==
            TSV_EXCEPTION) {
      free(keys);
      return TSV_EXCEPTION;
    }
  }
  free(keys);
  if (is_typed_array(obj) && typed_array_length((tsview *)obj)) {
    type_error(frozen ? "Cannot freeze array buffer views with elements"
                      : "Cannot seal array buffer views with elements");
    return TSV_EXCEPTION;
  }
  return value;
}

static tsv test_integrity(tsv value, bool frozen) {
  if (!is_object(value))
    return TSV_TRUE;
  tsobject *obj = object_storage(value);
  if (!obj->properties.nonextensible)
    return TSV_FALSE;
  if (frozen && is_typed_array(obj) && typed_array_length((tsview *)obj))
    return TSV_FALSE;
  if (is_array(value)) {
    const tsarray *array = (tsarray *)obj;
    if (frozen && !array->length_readonly)
      return TSV_FALSE;
    for (uint32_t i = 0; i < array->extent; i++)
      if (dense_has(array, i))
        return TSV_FALSE;
  }
  for (uint32_t i = 0; i < obj->properties.count; i++) {
    unsigned flags = descriptor_flags(obj, i);
    if (flags & integrity_mask(flags, frozen))
      return TSV_FALSE;
  }
  return TSV_TRUE;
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

static tsv from_own_descriptor(tsobject *obj, uint64_t slot, tsv value) {
  unsigned flags = descriptor_flags(obj, slot);
  tsv descriptor = tsllvm_rt_object_new();
  tsobject *out = as_object(descriptor);
  if (flags & ACCESSOR) {
    tsaccessor acc = own_accessors(obj, slot);
    define(out, ascii("get"), acc.get, DATA_PROPERTY);
    define(out, ascii("set"), acc.set, DATA_PROPERTY);
  } else {
    tsv current = get_own(obj, slot, value);
    if (current == TSV_EXCEPTION)
      return current;
    define(out, ascii("value"), current, DATA_PROPERTY);
    define(out, ascii("writable"), from_bool(flags & WRITABLE), DATA_PROPERTY);
  }
  define(out, ascii("enumerable"), from_bool(flags & ENUMERABLE),
         DATA_PROPERTY);
  define(out, ascii("configurable"), from_bool(flags & CONFIGURABLE),
         DATA_PROPERTY);
  return descriptor;
}

static tsv get_own_property_descriptor(tsv value, tsstr *key) {
  tsobject *obj = object_storage(value);
  uint64_t slot = own_slot(obj, key);
  if (slot == MISSING_SLOT)
    return TSV_UNDEFINED;
  return from_own_descriptor(obj, slot, value);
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
  tsobject *obj = object_storage(value);
  tsv result = tsllvm_rt_object_new();
  uint32_t count;
  tsorderedkey *keys = ordered_keys(obj, false, &count);
  for (uint32_t i = 0; i < count; i++) {
    tsv descriptor = from_own_descriptor(obj, keys[i].slot, value);
    if (descriptor == TSV_EXCEPTION) {
      result = TSV_EXCEPTION;
      break;
    }
    define(as_object(result), keys[i].key, descriptor, DATA_PROPERTY);
  }
  free(keys);
  return result;
}

static tsv define_properties(tsv out, tsv properties) {
  properties = to_object(properties);
  if (properties == TSV_EXCEPTION)
    return properties;
  tsobject *source = object_storage(properties);
  uint32_t count;
  tsorderedkey *keys = ordered_keys(source, false, &count);
  requested_descriptor *requests =
      count ? xrealloc(NULL, count * sizeof *requests) : NULL;
  uint32_t used = 0;
  for (uint32_t i = 0; i < count; i++) {
    tsstr *key = keys[i].key;
    uint64_t slot = own_slot(source, key);
    if (slot == MISSING_SLOT || !(slot_flags(source, slot) & ENUMERABLE))
      continue;
    tsv descriptor = get_own(source, slot, properties);
    if (descriptor == TSV_EXCEPTION ||
        !read_descriptor(descriptor, &requests[used])) {
      out = TSV_EXCEPTION;
      break;
    }
    keys[used++].key = key;
  }
  if (out != TSV_EXCEPTION) {
    for (uint32_t i = 0; i < used; i++)
      if (define_own_or_throw(out, keys[i].key, requests[i]) == TSV_EXCEPTION) {
        out = TSV_EXCEPTION;
        break;
      }
  }
  free(keys);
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
    tsobject *obj = object_storage(value);
    uint32_t count;
    tsorderedkey *keys = ordered_keys(obj, false, &count);
    for (uint32_t j = 0; j < count; j++) {
      tsstr *key = keys[j].key;
      uint64_t slot = own_slot(obj, key);
      if (slot == MISSING_SLOT || !(slot_flags(obj, slot) & ENUMERABLE))
        continue;
      tsv data = get_own(obj, slot, value);
      if (data == TSV_EXCEPTION ||
          tsllvm_rt_object_set(out, from_key(key), data, true) ==
              TSV_EXCEPTION) {
        free(keys);
        return TSV_EXCEPTION;
      }
    }
    free(keys);
  }
  return out;
}
