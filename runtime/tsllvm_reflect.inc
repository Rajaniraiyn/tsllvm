// Reflect uses the same internal methods as property syntax and Object APIs.
// It validates targets without boxing primitives and returns rejected writes
// as booleans.
typedef enum {
  REFLECT_defineProperty,
  REFLECT_deleteProperty,
  REFLECT_get,
  REFLECT_getOwnPropertyDescriptor,
  REFLECT_getPrototypeOf,
  REFLECT_has,
  REFLECT_isExtensible,
  REFLECT_ownKeys,
  REFLECT_preventExtensions,
  REFLECT_set,
  REFLECT_setPrototypeOf,
} tsreflect_operation;

static tsv reflect_own_keys(tsv target) {
  uint32_t count;
  tsorderedkey *keys = ordered_keys(object_storage(target), false, &count);
  tsv result = tsllvm_rt_array_new();
  for (uint32_t i = 0; i < count; ++i)
    create_element(result, i, from_key(keys[i].key));
  free(keys);
  return result;
}

static tsv reflect_property(tsreflect_operation operation, const char *name,
                            const tsv *args, uint64_t count) {
  tsv target = tsllvm_rt_arg(args, count, 0);
  if (!is_object(target))
    return PROPERTY_ERROR(ascii("Reflect."), ascii(name),
                          ascii(" called on non-object"));
  switch (operation) {
  case REFLECT_getPrototypeOf:
    return get_prototype(target);
  case REFLECT_isExtensible:
    return from_bool(is_extensible(target));
  case REFLECT_ownKeys:
    return reflect_own_keys(target);
  case REFLECT_preventExtensions:
    return from_bool(prevent_extensions(target));
  case REFLECT_setPrototypeOf: {
    tsv prototype = tsllvm_rt_arg(args, count, 1);
    if (!is_object(prototype) && prototype != TSV_NULL)
      return PROPERTY_ERROR(
          ascii("Object prototype may only be an Object or null: "),
          diagnostic_value(prototype));
    return from_bool(set_prototype(target, prototype));
  }
  default:
    break;
  }
  tsv key = tsllvm_rt_property_key(tsllvm_rt_arg(args, count, 1));
  if (key == TSV_EXCEPTION)
    return key;
  tsstr *property = as_str(key);
  switch (operation) {
  case REFLECT_defineProperty: {
    requested_descriptor desc;
    if (!read_descriptor(tsllvm_rt_arg(args, count, 2), &desc))
      return TSV_EXCEPTION;
    define_result result = define_own_property(target, property, desc);
    return result == DEFINE_ABRUPT ? TSV_EXCEPTION
                                   : from_bool(result == DEFINE_OK);
  }
  case REFLECT_deleteProperty:
    return delete_property(target, property);
  case REFLECT_get:
    return get_object_property(target, property, count > 2 ? args[2] : target,
                               NULL);
  case REFLECT_getOwnPropertyDescriptor:
    return get_own_property_descriptor(target, property);
  case REFLECT_has:
    return has_property(target, property);
  case REFLECT_set:
    return set_property(target, count > 3 ? args[3] : target, property,
                        tsllvm_rt_arg(args, count, 2), false);
  default:
    abort();
  }
}

#define REFLECT_PROPERTY(name)                                                 \
  static tsv reflect_##name(tsv self, tsv receiver, const tsv *args,           \
                            uint64_t count, NATIVE_NEW_TARGET) {               \
    (void)self;                                                                \
    (void)receiver;                                                            \
    return reflect_property(REFLECT_##name, #name, args, count);               \
  }
REFLECT_PROPERTY(defineProperty)
REFLECT_PROPERTY(deleteProperty)
REFLECT_PROPERTY(get)
REFLECT_PROPERTY(getOwnPropertyDescriptor)
REFLECT_PROPERTY(getPrototypeOf)
REFLECT_PROPERTY(has)
REFLECT_PROPERTY(isExtensible)
REFLECT_PROPERTY(ownKeys)
REFLECT_PROPERTY(preventExtensions)
REFLECT_PROPERTY(set)
REFLECT_PROPERTY(setPrototypeOf)
#undef REFLECT_PROPERTY

static tsv reflect_apply(tsv self, tsv receiver, const tsv *args,
                         uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv target = tsllvm_rt_arg(args, count, 0);
  if (!is_function(target))
    return not_callable("apply", target);
  return apply_with_list(target, tsllvm_rt_arg(args, count, 1),
                         tsllvm_rt_arg(args, count, 2));
}

static tsv reflect_construct(tsv self, tsv receiver, const tsv *args,
                             uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv target = tsllvm_rt_arg(args, count, 0);
  if (!is_constructor(target))
    return PROPERTY_ERROR(call_diagnostic_value(target),
                          ascii(" is not a constructor"));
  tsv new_target_value = count > 2 ? args[2] : target;
  if (!is_constructor(new_target_value))
    return PROPERTY_ERROR(call_diagnostic_value(new_target_value),
                          ascii(" is not a constructor"));
  tsv *list;
  uint64_t length;
  if (!argument_list(tsllvm_rt_arg(args, count, 1), &list, &length))
    return TSV_EXCEPTION;
  tsv result = construct(target, new_target_value, list, length);
  free(list);
  return result;
}
