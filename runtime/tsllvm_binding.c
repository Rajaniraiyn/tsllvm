// Included by tsllvm_objects.h to share the internal property primitives.

static void install_arguments_iterator(tsobject *arguments);

static bool is_excluded_key(tsstr *key, const tsv *excluded, uint64_t count) {
  for (uint64_t i = 0; i < count; i++)
    if (str_eq(key, as_str(excluded[i])))
      return true;
  return false;
}

tsv tsllvm_rt_copy_data_properties(tsv target, tsv source, const tsv *excluded,
                                   uint64_t count) {
  tsobject *to = as_object(target);
  if (is_str(source)) {
    tsstr *text = as_str(source);
    for (uint32_t i = 0; i < text->len; i++) {
      tsstr *key = num_to_str(i);
      if (!is_excluded_key(key, excluded, count)) {
        tsstr *unit = str_alloc(1);
        unit->units[0] = text->units[i];
        define(to, key, from_str(unit), DATA_PROPERTY);
      }
    }
  } else if (is_object(source)) {
    if (is_function(source))
      init_function(source);
    tsobject *from = as_object(source);
    uint32_t length;
    tsorderedkey *keys = ordered_keys(from, false, &length);
    for (uint32_t i = 0; i < length; i++) {
      tsstr *key = keys[i].key;
      if (is_excluded_key(key, excluded, count))
        continue;
      // A getter can remove, replace, or reorder a later property. Keys are
      // snapshotted once, but each own descriptor is checked just before Get.
      uint64_t index = own_slot(from, key);
      if (index == MISSING_SLOT || !(slot_flags(from, index) & ENUMERABLE))
        continue;
      tsv value = get_own(from, index, source);
      if (value == TSV_EXCEPTION) {
        free(keys);
        return value;
      }
      define(to, key, value, DATA_PROPERTY);
    }
    free(keys);
  }
  return target;
}

STATIC_STR(key_callee, "callee")

static tsv restricted_arguments_property(tsv self, tsv receiver,
                                         const tsv *args, uint64_t count,
                                         tsv new_target) {
  (void)new_target;
  (void)self;
  (void)receiver;
  (void)args;
  (void)count;
  type_error(
      "'caller', 'callee', and 'arguments' properties may not be accessed on "
      "strict mode functions or the arguments objects for calls to them");
  return TSV_EXCEPTION;
}

tsv tsllvm_rt_arguments_new(tsv function, const tsv *args, uint64_t count,
                            uint64_t mapped) {
  tsv value = tsllvm_rt_object_new();
  tsobject *obj = as_object(value);
  obj->properties.arguments = true;
  for (uint64_t i = 0; i < count; i++)
    define(obj, num_to_str(i), args[i], DATA_PROPERTY);
  define(obj, key_length(), from_d(count), WRITABLE | CONFIGURABLE);
  if (mapped) {
    define(obj, key_callee(), function, WRITABLE | CONFIGURABLE);
  } else {
    static tsaccessor poison;
    if (!poison.get) {
      tsv thrower = native(restricted_arguments_property, "", 0);
      poison = (tsaccessor){thrower, thrower};
    }
    define(obj, key_callee(), (uintptr_t)&poison, ACCESSOR);
  }
  install_arguments_iterator(obj);
  return value;
}

void tsllvm_rt_arguments_map(tsv arguments, tsv *cell, uint64_t index) {
  tsobject *obj = as_object(arguments);
  tsstr *key = num_to_str(index);
  if (own_index(obj, key) != UINT32_MAX)
    define(obj, key, (uintptr_t)cell, DATA_PROPERTY | MAPPED);
}
