// Included after the object storage and error helpers.
static bool strict_eq(tsv a, tsv b);

static bool same_value(tsv a, tsv b) {
  if (!is_num(a) || !is_num(b))
    return strict_eq(a, b);
  double x = to_d(a), y = to_d(b);
  return (isnan(x) && isnan(y)) || (x == y && signbit(x) == signbit(y));
}

static tsobject *object_storage(tsv value) {
  if (is_function(value))
    init_function(value);
  return as_object(value);
}

typedef enum {
  DEFINE_OK,
  DEFINE_INCOMPATIBLE,
  DEFINE_NOT_EXTENSIBLE,
  DEFINE_INVALID_INDEX,
  DEFINE_READONLY_LENGTH,
  DEFINE_BLOCKED_LENGTH,
  DEFINE_ABRUPT,
  DEFINE_PROXY_REJECTED,
} define_result;

#define DESCRIPTOR_ATTRIBUTES (ENUMERABLE | CONFIGURABLE | WRITABLE)

static tsaccessor own_accessors(tsobject *obj, uint64_t slot) {
  return *(tsaccessor *)(uintptr_t)obj->properties.slots[slot];
}

// Compare only fields present in the request. Data values on fixed properties
// use SameValue so NaN is accepted and the signs of zero remain distinct.
static bool compatible_descriptor(requested_descriptor current,
                                  requested_descriptor desc) {
  if (current.flags & CONFIGURABLE)
    return true;
  bool accessor = (current.present & (HAS_GET | HAS_SET)) != 0;
  bool changes_kind = accessor ? (desc.present & (HAS_VALUE | WRITABLE))
                               : (desc.present & (HAS_GET | HAS_SET));
  if (((current.flags ^ desc.flags) & desc.present &
       (ENUMERABLE | CONFIGURABLE)) ||
      changes_kind)
    return false;
  if (accessor)
    return (!(desc.present & HAS_GET) || current.get == desc.get) &&
           (!(desc.present & HAS_SET) || current.set == desc.set);
  return (current.flags & WRITABLE) ||
         (!(desc.flags & WRITABLE) && (!(desc.present & HAS_VALUE) ||
                                       same_value(current.value, desc.value)));
}

// A null record requests only attributes. Ordinary module namespaces can
// report those without reading an uninitialized export cell.
static tsv own_descriptor_at(tsv value, tsobject *obj, uint64_t slot,
                             unsigned *flags, requested_descriptor *desc) {
  if (slot == MISSING_SLOT)
    return TSV_FALSE;
  unsigned attrs = slot_flags(obj, slot);
  if (obj->properties.module_namespace && (attrs & ACCESSOR))
    attrs = (attrs & ENUMERABLE) | WRITABLE;
  if (flags)
    *flags = attrs;
  if (desc) {
    *desc = (requested_descriptor){.present = ENUMERABLE | CONFIGURABLE,
                                   .flags = attrs & DESCRIPTOR_ATTRIBUTES};
    if (attrs & ACCESSOR) {
      tsaccessor pair = own_accessors(obj, slot);
      desc->present |= HAS_GET | HAS_SET;
      desc->get = pair.get;
      desc->set = pair.set;
    } else {
      desc->present |= HAS_VALUE | WRITABLE;
      desc->value = get_own(obj, slot, value);
      if (desc->value == TSV_EXCEPTION)
        return TSV_EXCEPTION;
    }
  }
  return TSV_TRUE;
}

static tsv own_descriptor(tsv value, tsstr *key, unsigned *flags,
                          requested_descriptor *desc) {
  if (proxy_kind(as_object(value)->header.kind)) {
    requested_descriptor proxy_desc;
    tsv result = PROXY_DISPATCH(value, GET_OWN, .key = key, .out = &proxy_desc);
    if (result == TSV_TRUE) {
      if (flags)
        *flags =
            proxy_desc.flags | ((proxy_desc.present & HAS_GET) ? ACCESSOR : 0);
      if (desc)
        *desc = proxy_desc;
    }
    return result;
  }
  tsobject *obj = object_storage(value);
  return own_descriptor_at(value, obj, own_slot(obj, key), flags, desc);
}

static define_result validate_and_apply_property_descriptor(
    tsv receiver, tsobject *obj, tsstr *key, uint64_t slot, tsarray *array,
    uint32_t index, requested_descriptor desc) {
  unsigned old_flags = slot == MISSING_SLOT ? 0 : slot_flags(obj, slot);
  bool was_accessor = (old_flags & ACCESSOR) != 0;
  bool wants_accessor = (desc.present & (HAS_GET | HAS_SET)) != 0;
  bool wants_data = (desc.present & (HAS_VALUE | WRITABLE)) != 0;
  bool changes_kind = was_accessor ? wants_data : wants_accessor;
  if (slot == MISSING_SLOT) {
    if (obj->properties.nonextensible)
      return DEFINE_NOT_EXTENSIBLE;
  } else if (!(old_flags & CONFIGURABLE)) {
    requested_descriptor current;
    if (own_descriptor_at(receiver, obj, slot, NULL, &current) == TSV_EXCEPTION)
      return DEFINE_ABRUPT;
    if (!compatible_descriptor(current, desc))
      return DEFINE_INCOMPATIBLE;
  }

  unsigned flags = old_flags & DESCRIPTOR_ATTRIBUTES;
  if (changes_kind)
    flags &= ~WRITABLE;
  flags = (flags & ~desc.present) | desc.flags;
  if (slot != MISSING_SLOT && flags == (old_flags & DESCRIPTOR_ATTRIBUTES) &&
      !(desc.present & (HAS_VALUE | HAS_GET | HAS_SET)))
    return DEFINE_OK;

  if (array && index != UINT32_MAX &&
      (wants_accessor || flags != DATA_PROPERTY))
    array_use_sparse(array);

  if (wants_accessor || (was_accessor && !wants_data)) {
    tsaccessor pair = was_accessor ? own_accessors(obj, slot)
                                   : (tsaccessor){TSV_UNDEFINED, TSV_UNDEFINED};
    if (desc.present & HAS_GET)
      pair.get = desc.get;
    if (desc.present & HAS_SET)
      pair.set = desc.set;
    tsaccessor *storage = heap_alloc(sizeof *storage);
    *storage = pair;
    define(obj, key, (uintptr_t)storage, flags | ACCESSOR);
  } else if (old_flags & MAPPED) {
    tsv *cell = (tsv *)(uintptr_t)obj->properties.slots[slot];
    if (desc.present & HAS_VALUE)
      *cell = desc.value;
    if (!(flags & WRITABLE))
      define(obj, key, *cell, flags);
    else if ((old_flags & DESCRIPTOR_ATTRIBUTES) != flags)
      define(obj, key, (uintptr_t)cell, flags | MAPPED);
  } else if ((old_flags & NATIVE_PROPERTY) && !(desc.present & HAS_VALUE)) {
    if ((old_flags & DESCRIPTOR_ATTRIBUTES) != flags)
      define(obj, key, obj->properties.slots[slot], flags | NATIVE_PROPERTY);
  } else {
    tsv data = TSV_UNDEFINED;
    if (desc.present & HAS_VALUE)
      data = desc.value;
    else if (slot != MISSING_SLOT && !was_accessor) {
      // Sparse conversion may have moved an indexed element.
      data = get_own(obj, own_slot(obj, key), receiver);
    }
    if (array && index != UINT32_MAX && !array->sparse)
      element_define(array, key, index, data);
    else
      define(obj, key, data, flags);
  }
  if (array && index != UINT32_MAX && index >= array->length)
    array->length = index + 1;
  return DEFINE_OK;
}

static define_result define_array_length(tsarray *array,
                                         requested_descriptor desc) {
  uint32_t length = array->length;
  if ((desc.present & HAS_VALUE) && !array_length_value(desc.value, &length))
    return DEFINE_ABRUPT;
  // Length conversion can reenter and change the current length descriptor.
  bool writable = (desc.present & WRITABLE) ? (desc.flags & WRITABLE) != 0
                                            : !array->length_readonly;
  if ((desc.present & (HAS_GET | HAS_SET)) ||
      (desc.flags & (ENUMERABLE | CONFIGURABLE)) ||
      (array->length_readonly && (writable || length != array->length)))
    return DEFINE_INCOMPATIBLE;
  bool complete = update_array_length(array, length);
  array->length_readonly = !writable;
  return complete ? DEFINE_OK : DEFINE_BLOCKED_LENGTH;
}

static define_result define_own_at(tsv receiver, tsobject *obj, tsstr *key,
                                   uint64_t slot, requested_descriptor desc) {
  if (slot == LENGTH_SLOT)
    return define_array_length((tsarray *)obj, desc);
  tsarray *array = obj->header.kind == TSV_HEAP_ARRAY ? (tsarray *)obj : NULL;
  uint32_t index = array ? array_index(key) : UINT32_MAX;
  if (index != UINT32_MAX && index >= array->length && array->length_readonly)
    return obj->properties.nonextensible ? DEFINE_NOT_EXTENSIBLE
                                         : DEFINE_READONLY_LENGTH;

  double numeric;
  if (is_typed_array(obj) && binary_numeric_key(key, &numeric)) {
    if (slot == MISSING_SLOT)
      return DEFINE_INVALID_INDEX;
    if ((desc.present & (HAS_GET | HAS_SET)) ||
        (desc.present & DATA_PROPERTY & ~desc.flags))
      return DEFINE_INCOMPATIBLE;
    if ((desc.present & HAS_VALUE) &&
        !typed_array_write((tsview *)obj, numeric, desc.value))
      return DEFINE_ABRUPT;
    return DEFINE_OK;
  }
  if (obj->properties.module_namespace && slot != MISSING_SLOT) {
    tsv current = get_own(obj, slot, receiver);
    if (current == TSV_EXCEPTION)
      return DEFINE_ABRUPT;
    if ((desc.flags & CONFIGURABLE) ||
        ((desc.present & (ENUMERABLE | WRITABLE)) & ~desc.flags) ||
        (desc.present & (HAS_GET | HAS_SET)) ||
        ((desc.present & HAS_VALUE) && !same_value(current, desc.value)))
      return DEFINE_INCOMPATIBLE;
    return DEFINE_OK;
  }
  return validate_and_apply_property_descriptor(receiver, obj, key, slot, array,
                                                index, desc);
}

static tsv define_error(tsstr *key, define_result result) {
  if (result == DEFINE_ABRUPT)
    return TSV_EXCEPTION;
  if (RT_LINKED(TSLLVM_LINK_PROXY) && result == DEFINE_PROXY_REJECTED)
    return proxy_falsish(PROXY_DEFINE, key);
  if (result == DEFINE_INVALID_INDEX) {
    type_error("Invalid typed array index");
    return TSV_EXCEPTION;
  }
  if (result == DEFINE_NOT_EXTENSIBLE || result == DEFINE_READONLY_LENGTH)
    return PROPERTY_ERROR(ascii("Cannot define property "), key,
                          ascii(", object is not extensible"));
  return PROPERTY_ERROR(ascii("Cannot redefine property: "), key);
}

static define_result define_own_property(tsv value, tsstr *key,
                                         requested_descriptor desc) {
  if (proxy_kind(as_object(value)->header.kind)) {
    define_result result;
    PROXY_DISPATCH(value, DEFINE, .key = key, .out = &result,
                   .descriptor = &desc);
    return result;
  }
  tsobject *obj = object_storage(value);
  return define_own_at(value, obj, key, own_slot(obj, key), desc);
}

static tsv define_own_or_throw(tsv value, tsstr *key,
                               requested_descriptor desc) {
  define_result result = define_own_property(value, key, desc);
  if (result == DEFINE_OK)
    return value;
  if (result == DEFINE_BLOCKED_LENGTH)
    while (is_proxy(value))
      value = *proxy_target_slot(value);
  if (result == DEFINE_BLOCKED_LENGTH)
    return blocked_array_length(((tsarray *)as_object(value))->length);
  return define_error(key, result);
}

static tsv set_exotic_receiver(tsv receiver, tsstr *key, tsv data,
                               bool strict) {
  unsigned flags;
  tsv found = own_descriptor(receiver, key, &flags, NULL);
  if (found == TSV_EXCEPTION)
    return found;
  if (found == TSV_TRUE && ((flags & ACCESSOR) || !(flags & WRITABLE)))
    return strict ? define_error(key, DEFINE_INCOMPATIBLE) : TSV_FALSE;
  requested_descriptor desc = {.present = HAS_VALUE, .value = data};
  if (found == TSV_FALSE) {
    desc.present |= DATA_PROPERTY;
    desc.flags = DATA_PROPERTY;
  }
  define_result result = define_own_property(receiver, key, desc);
  if (result == DEFINE_OK)
    return TSV_TRUE;
  if (result == DEFINE_ABRUPT || strict)
    return define_error(key, result);
  return TSV_FALSE;
}
