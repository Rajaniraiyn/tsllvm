// Included by tsllvm_core_builtins.inc after primitive boxing.

static bool same_value(tsv a, tsv b) {
  if (!is_num(a) || !is_num(b))
    return strict_eq(a, b);
  double x = to_d(a), y = to_d(b);
  return (isnan(x) && isnan(y)) || (x == y && signbit(x) == signbit(y));
}

static tsv object_is(tsv self, tsv receiver, const tsv *args, uint64_t n,
                     NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return from_bool(
      same_value(tsllvm_rt_arg(args, n, 0), tsllvm_rt_arg(args, n, 1)));
}

static tsobject *object_storage(tsv value) {
  if (is_function(value))
    init_function(value);
  return as_object(value);
}

static tsv object_get_prototype(tsv self, tsv receiver, const tsv *args,
                                uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = to_object(tsllvm_rt_arg(args, n, 0));
  if (value == TSV_EXCEPTION)
    return value;
  return object_storage(value)->properties.prototype;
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

static tsv object_prevent_extensions(tsv self, tsv receiver, const tsv *args,
                                     uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = tsllvm_rt_arg(args, n, 0);
  if (is_object(value)) {
    tsobject *obj = object_storage(value);
    if (is_typed_array(obj)) {
      tsview *view = (tsview *)obj;
      tsbuffer *buffer = view_buffer(view);
      if (buffer->variable && (!buffer->shared || view->length == UINT64_MAX)) {
        type_error("Cannot prevent extensions");
        return TSV_EXCEPTION;
      }
    }
    obj->properties.nonextensible = true;
  }
  return value;
}

static tsv object_is_extensible(tsv self, tsv receiver, const tsv *args,
                                uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv value = tsllvm_rt_arg(args, n, 0);
  return from_bool(is_object(value) &&
                   !object_storage(value)->properties.nonextensible);
}

static unsigned integrity_mask(unsigned flags, bool frozen) {
  return CONFIGURABLE | (frozen && !(flags & ACCESSOR) ? WRITABLE : 0);
}

static tsv set_integrity(tsv value, bool frozen) {
  if (!is_object(value))
    return value;
  tsobject *obj = object_storage(value);
  if (object_prevent_extensions(TSV_UNDEFINED, TSV_UNDEFINED, &value, 1,
                                TSV_UNDEFINED) == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  if (is_typed_array(obj) && typed_array_length((tsview *)obj)) {
    type_error(frozen ? "Cannot freeze array buffer views with elements"
                      : "Cannot seal array buffer views with elements");
    return TSV_EXCEPTION;
  }
  if (is_array(value)) {
    tsarray *array = (tsarray *)obj;
    array_use_sparse(array);
    if (frozen)
      array->length_readonly = true;
  }
  if (obj->properties.module_namespace && frozen && obj->properties.count)
    return PROPERTY_ERROR(ascii("Cannot redefine property: "),
                          fields_of(obj)[0].key);
  for (uint32_t i = 0; i < obj->properties.count; i++) {
    tsproperty field = fields_of(obj)[i];
    unsigned mask = integrity_mask(field.flags, frozen);
    if (field.flags & mask) {
      uint64_t bits = obj->properties.slots[i];
      unsigned flags = field.flags & ~mask;
      if (frozen && (flags & MAPPED)) {
        bits = *(tsv *)(uintptr_t)bits;
        flags &= ~MAPPED;
      } else if (!(flags & RAW_PROPERTY)) {
        bits = decode_field(field.field, bits);
      }
      define(obj, field.key, bits, flags);
    }
  }
  return value;
}

static tsv test_integrity(tsv value, bool frozen) {
  if (!is_object(value))
    return TSV_TRUE;
  tsobject *obj = object_storage(value);
  if (!obj->properties.nonextensible ||
      (obj->properties.module_namespace && frozen && obj->properties.count))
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
    unsigned flags = fields_of(obj)[i].flags;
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

typedef struct {
  unsigned present, flags;
  tsv value, get, set;
} requested_descriptor;

enum { HAS_VALUE = 1 << 8, HAS_GET = 1 << 9, HAS_SET = 1 << 10 };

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
    uint64_t slot;
    tsobject *holder = lookup(value, ascii(keys[i]), &slot);
    if (!holder)
      continue;
    tsv entry = get_own(holder, slot, value);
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

static bool define_array_length(tsarray *array, requested_descriptor desc) {
  uint32_t length = array->length;
  if ((desc.present & HAS_VALUE) && !array_length_value(desc.value, &length))
    return false;
  bool writable = (desc.present & WRITABLE) ? (desc.flags & WRITABLE) != 0
                                            : !array->length_readonly;
  if ((desc.present & (HAS_GET | HAS_SET)) ||
      (desc.flags & (ENUMERABLE | CONFIGURABLE)) ||
      (array->length_readonly && (writable || length != array->length))) {
    type_error("Cannot redefine property: length");
    return false;
  }
  bool complete = update_array_length(array, length);
  array->length_readonly = !writable;
  if (!complete)
    blocked_array_length(array->length);
  return complete;
}

static bool apply_descriptor(tsv value, tsstr *key, requested_descriptor desc) {
  tsobject *obj = object_storage(value);
  tsarray *array = is_array(value) ? (tsarray *)obj : NULL;
  uint32_t index = array ? array_index(key) : UINT32_MAX;
  if (array && str_eq(key, key_length()))
    return define_array_length(array, desc);
  if (index != UINT32_MAX) {
    if (index >= array->length && array->length_readonly) {
      PROPERTY_ERROR(ascii("Cannot define property "), key,
                     ascii(", object is not extensible"));
      return false;
    }
    array_use_sparse(array);
  }
  double numeric;
  if (is_typed_array(obj) && binary_numeric_key(key, &numeric)) {
    if (!binary_valid_index((tsview *)obj, numeric)) {
      type_error("Invalid typed array index");
      return false;
    }
    if ((desc.present & (HAS_GET | HAS_SET)) ||
        (desc.present & DATA_PROPERTY & ~desc.flags)) {
      PROPERTY_ERROR(ascii("Cannot redefine property: "), key);
      return false;
    }
    return !(desc.present & HAS_VALUE) ||
           typed_array_write((tsview *)obj, numeric, desc.value);
  }
  uint32_t slot = own_index(obj, key);
  if (obj->properties.module_namespace && slot != UINT32_MAX) {
    tsv current = get_own(obj, slot, value);
    if (current == TSV_EXCEPTION)
      return false;
    if ((desc.flags & CONFIGURABLE) ||
        ((desc.present & ENUMERABLE) && !(desc.flags & ENUMERABLE)) ||
        ((desc.present & WRITABLE) && !(desc.flags & WRITABLE)) ||
        (desc.present & (HAS_GET | HAS_SET)) ||
        ((desc.present & HAS_VALUE) && !same_value(current, desc.value))) {
      PROPERTY_ERROR(ascii("Cannot redefine property: "), key);
      return false;
    }
    return true;
  }
  unsigned flags = 0;
  bool new_accessor = (desc.present & (HAS_GET | HAS_SET)) != 0;
  bool new_data = (desc.present & (HAS_VALUE | WRITABLE)) != 0;
  tsv data = TSV_UNDEFINED;
  tsv *mapped = NULL;
  tsaccessor acc = {TSV_UNDEFINED, TSV_UNDEFINED};
  if (slot == UINT32_MAX) {
    if (obj->properties.nonextensible) {
      PROPERTY_ERROR(ascii("Cannot define property "), key,
                     ascii(", object is not extensible"));
      return false;
    }
  } else {
    tsproperty field = fields_of(obj)[slot];
    uint64_t raw = obj->properties.slots[slot];
    flags = field.flags;
    bool old_accessor = (flags & ACCESSOR) != 0;
    if (old_accessor)
      acc = *(tsaccessor *)(uintptr_t)raw;
    else if (flags & MAPPED) {
      mapped = (tsv *)(uintptr_t)raw;
      data = *mapped;
    } else {
      data = get_own(obj, slot, value);
    }

    bool changes_kind =
        (old_accessor && new_data) || (!old_accessor && new_accessor);
    if (!(flags & CONFIGURABLE)) {
      const unsigned required_same = ENUMERABLE | CONFIGURABLE;
      if (((flags ^ desc.flags) & desc.present & required_same) ||
          changes_kind ||
          (old_accessor && (desc.present & HAS_GET) && desc.get != acc.get) ||
          (old_accessor && (desc.present & HAS_SET) && desc.set != acc.set) ||
          (!old_accessor && !(flags & WRITABLE) &&
           ((desc.flags & WRITABLE) ||
            ((desc.present & HAS_VALUE) && !same_value(data, desc.value))))) {
        PROPERTY_ERROR(ascii("Cannot redefine property: "), key);
        return false;
      }
    }
    if (changes_kind)
      flags &= ENUMERABLE | CONFIGURABLE;
  }

  flags = (flags & ~desc.present) | desc.flags;
  if (new_accessor || (flags & ACCESSOR)) {
    if (desc.present & HAS_GET)
      acc.get = desc.get;
    if (desc.present & HAS_SET)
      acc.set = desc.set;
    tsaccessor *pair = heap_alloc(sizeof *pair);
    *pair = acc;
    define(obj, key, (uintptr_t)pair, flags | ACCESSOR);
  } else {
    if (desc.present & HAS_VALUE)
      data = desc.value;
    if (mapped && (desc.present & HAS_VALUE))
      *mapped = data;
    if (mapped && (flags & WRITABLE)) {
      define(obj, key, (uintptr_t)mapped, flags);
    } else {
      define(obj, key, data, flags & ~(MAPPED | NATIVE_PROPERTY));
    }
  }
  if (index != UINT32_MAX && index >= array->length)
    array->length = index + 1;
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
      !read_descriptor(tsllvm_rt_arg(args, n, 2), &desc) ||
      !apply_descriptor(value, as_str(key), desc))
    return TSV_EXCEPTION;
  return value;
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
  tsobject *obj = object_storage(value);
  uint64_t slot = own_slot(obj, as_str(key));
  if (slot == MISSING_SLOT)
    return TSV_UNDEFINED;
  unsigned flags = slot_flags(obj, slot);
  tsv descriptor = tsllvm_rt_object_new();
  tsobject *out = as_object(descriptor);
  if (obj->properties.module_namespace) {
    tsv current = get_own(obj, slot, value);
    if (current == TSV_EXCEPTION)
      return current;
    define(out, ascii("value"), current, DATA_PROPERTY);
    define(out, ascii("writable"), TSV_TRUE, DATA_PROPERTY);
  } else if (flags & ACCESSOR) {
    tsaccessor acc = *(tsaccessor *)(uintptr_t)obj->properties.slots[slot];
    define(out, ascii("get"), acc.get, DATA_PROPERTY);
    define(out, ascii("set"), acc.set, DATA_PROPERTY);
  } else {
    define(out, ascii("value"), get_own(obj, slot, value), DATA_PROPERTY);
    define(out, ascii("writable"), from_bool(flags & WRITABLE), DATA_PROPERTY);
  }
  define(out, ascii("enumerable"), from_bool(flags & ENUMERABLE),
         DATA_PROPERTY);
  define(out, ascii("configurable"), from_bool(flags & CONFIGURABLE),
         DATA_PROPERTY);
  return descriptor;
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
      if (!apply_descriptor(out, keys[i].key, requests[i])) {
        out = TSV_EXCEPTION;
        break;
      }
  }
  free(keys);
  free(requests);
  return out;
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
