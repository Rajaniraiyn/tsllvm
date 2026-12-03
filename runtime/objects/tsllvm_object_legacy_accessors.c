// Included after the shared object and property descriptor operations.

static tsv legacy_define_accessor(tsv receiver, tsv name, tsv callback,
                                  bool getter) {
  tsv object = to_object(receiver);
  if (object == TSV_EXCEPTION)
    return object;
  if (!is_function(callback))
    return type_error(
        getter ? "Object.prototype.__defineGetter__: Expecting function"
               : "Object.prototype.__defineSetter__: Expecting function");
  tsv key = tsllvm_rt_property_key(name);
  if (key == TSV_EXCEPTION)
    return key;
  requested_descriptor desc = {.present = ENUMERABLE | CONFIGURABLE,
                               .flags = ENUMERABLE | CONFIGURABLE};
  if (getter) {
    desc.present |= HAS_GET;
    desc.get = callback;
  } else {
    desc.present |= HAS_SET;
    desc.set = callback;
  }
  return define_own_or_throw(object, as_str(key), desc) == TSV_EXCEPTION
             ? TSV_EXCEPTION
             : TSV_UNDEFINED;
}

static tsv legacy_lookup_accessor(tsv receiver, tsv name, bool getter) {
  tsv object = to_object(receiver);
  if (object == TSV_EXCEPTION)
    return object;
  tsv key = tsllvm_rt_property_key(name);
  if (key == TSV_EXCEPTION)
    return key;
  while (is_object(object)) {
    requested_descriptor desc;
    tsv found = own_descriptor(object, as_str(key), NULL, &desc);
    if (found == TSV_EXCEPTION)
      return found;
    if (found == TSV_TRUE) {
      unsigned field = getter ? HAS_GET : HAS_SET;
      if (!(desc.present & field))
        return TSV_UNDEFINED;
      return getter ? desc.get : desc.set;
    }
    object = get_prototype(object);
  }
  return object == TSV_EXCEPTION ? object : TSV_UNDEFINED;
}

#define DEFINE_ACCESSOR(name, getter)                                          \
  static tsv name(tsv self, tsv receiver, const tsv *args, uint64_t count,     \
                  NATIVE_NEW_TARGET) {                                         \
    (void)self;                                                                \
    return legacy_define_accessor(receiver, tsllvm_rt_arg(args, count, 0),     \
                                  tsllvm_rt_arg(args, count, 1), getter);      \
  }
DEFINE_ACCESSOR(object_define_getter, true)
DEFINE_ACCESSOR(object_define_setter, false)
#undef DEFINE_ACCESSOR

#define LOOKUP_ACCESSOR(name, getter)                                          \
  static tsv name(tsv self, tsv receiver, const tsv *args, uint64_t count,     \
                  NATIVE_NEW_TARGET) {                                         \
    (void)self;                                                                \
    return legacy_lookup_accessor(receiver, tsllvm_rt_arg(args, count, 0),     \
                                  getter);                                     \
  }
LOOKUP_ACCESSOR(object_lookup_getter, true)
LOOKUP_ACCESSOR(object_lookup_setter, false)
#undef LOOKUP_ACCESSOR
