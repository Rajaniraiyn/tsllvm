// Included by tsllvm_rt.c after the shared object and property operations.

enum {
  PRIVATE_FIELD,
  PRIVATE_METHOD,
  PRIVATE_ACCESSOR,
  PRIVATE_STACK,
  PRIVATE_CALL_SITE,
};
enum { CLASS_FIELD_PRIVATE = 1, CLASS_FIELD_LITERAL = 2 };

typedef struct tsstack_snapshot tsstack_snapshot;

typedef struct {
  tsstr *key;
  tsv initializer;
  bool private;
  bool literal;
} tsclassfield;

struct tsprivate {
  tsprivate *next;
  tsv brand;
  tsstr *key;
  uint8_t kind;
  union {
    tsv value;
    tsstack_snapshot *stack;
    const uint8_t *call_site;
  };
  tsaccessor accessor;
};

struct tsclass {
  tscode body;
  tsv prototype;
  bool derived;
  tsprivate *methods;
  tsclassfield *fields;
  size_t field_count, field_capacity;
  tsv predicted_prototype;
  tsshape *predicted_layout;
  tsshape *initial_layout;
  bool initial_layout_known;
};

static bool is_constructor(tsv value) {
  if (!is_function(value))
    return false;
  tsfunction *fn = as_function(value);
  return fn->ordinary || fn->class || fn->construct || fn->code == error_call ||
         fn->code == array_call;
}

tsv tsllvm_rt_class_parent(tsv heritage) {
  init_intrinsics();
  if (heritage == TSV_HOLE)
    return object_prototype;
  if (heritage == TSV_NULL)
    return TSV_NULL;
  if (!is_constructor(heritage))
    return PROPERTY_ERROR(ascii("Class extends value "),
                          diagnostic_value(heritage),
                          ascii(" is not a constructor or null"));
  tsv proto = get_property(heritage, key_prototype());
  if (proto == TSV_EXCEPTION || proto == TSV_NULL || is_object(proto))
    return proto;
  return PROPERTY_ERROR(
      ascii("Class extends value does not have valid prototype property "),
      diagnostic_value(proto));
}

static tsv reject_class_call(tsv self, tsv receiver, const tsv *args,
                             uint64_t count, tsv new_target) {
  (void)receiver;
  (void)args;
  (void)count;
  (void)new_target;
  tsstr *name = as_str(as_function(self)->name);
  if (!name->len) {
    type_error("Class constructors cannot be invoked without 'new'");
    return TSV_EXCEPTION;
  }
  return PROPERTY_ERROR(ascii("Class constructor "), name,
                        ascii(" cannot be invoked without 'new'"));
}

tsv tsllvm_rt_class_create(tsv body, tsv name, tsv source, tsv heritage,
                           tsv parent) {
  tsv value = body == TSV_UNDEFINED
                  ? tsllvm_rt_closure(reject_class_call, name, source, 0, 0, 0)
                  : body;
  tsfunction *fn = as_function(value);
  tsclass *class = heap_alloc_layout(sizeof *class, HEAP_CLASS);
  tsv proto = object_new(parent, TSV_HEAP_OBJECT);
  *class = (tsclass){.body = body == TSV_UNDEFINED ? NULL : fn->code,
                     .prototype = proto,
                     .derived = heritage != TSV_HOLE};
  fn->class = class;
  fn->home = proto;
  fn->name = name;
  fn->source = source;
  fn->code = reject_class_call;
  init_function(value);
  if (is_function(heritage))
    fn->object.properties.prototype = heritage;
  define(&fn->object, key_prototype(), proto, 0);
  define(as_object(proto), key_constructor(), value, WRITABLE | CONFIGURABLE);
  return value;
}

tsv tsllvm_rt_class_prototype(tsv value) {
  return as_function(value)->class->prototype;
}

tsv tsllvm_rt_function_set_name(tsv function, tsv name) {
  set_function_initial_name(as_function(function), name);
  return function;
}

void tsllvm_rt_home_set(tsv function, tsv home) {
  as_function(function)->home = home;
}

tsv tsllvm_rt_home_get(tsv function) { return as_function(function)->home; }

tsv tsllvm_rt_home_base(tsv home) { return get_prototype(home); }

static tsprivate *find_private(tsprivate *list, tsv brand, tsstr *key) {
  for (; list; list = list->next)
    if (list->brand == brand && str_eq(list->key, key))
      return list;
  return NULL;
}

static tsprivate *add_private(tsprivate **list, tsv brand, tsstr *key,
                              uint8_t kind, tsv value) {
  tsprivate *element = heap_alloc_layout(sizeof *element, HEAP_PRIVATE_ELEMENT);
  *element = (tsprivate){.next = *list,
                         .brand = brand,
                         .key = key,
                         .kind = kind,
                         .value = value,
                         .accessor = {TSV_UNDEFINED, TSV_UNDEFINED}};
  *list = element;
  return element;
}

static tsv install_private(tsv receiver, const tsprivate *element) {
  tsprivate **list = &as_object(receiver)->private_elements;
  if (find_private(*list, element->brand, element->key))
    return PROPERTY_ERROR(ascii("Cannot initialize "), element->key,
                          ascii(" twice on the same object"));
  tsprivate *copy = add_private(list, element->brand, element->key,
                                element->kind, element->value);
  copy->accessor = element->accessor;
  return receiver;
}

tsv tsllvm_rt_class_static_key(tsv key) {
  if (str_eq(as_str(key), key_prototype())) {
    type_error("Classes may not have a static property named 'prototype'");
    return TSV_EXCEPTION;
  }
  return key;
}

tsv tsllvm_rt_class_method(tsv brand, tsv home, tsv key, tsv function,
                           uint64_t mode) {
  uint64_t kind = mode & 3;
  tsfunction *fn = as_function(function);
  fn->home = home;
  if (!(mode & 4)) {
    if ((mode & 8) && tsllvm_rt_class_static_key(key) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    return define_method(home, as_str(key), function, kind,
                         WRITABLE | CONFIGURABLE, true);
  }

  tsprivate **list = mode & 8 ? &as_object(brand)->private_elements
                              : &as_function(brand)->class->methods;
  tsstr *name = as_str(key);
  tsprivate *element = find_private(*list, brand, name);
  if (kind) {
    set_function_initial_name(
        fn,
        from_str(str_concat(kind == 2 ? get_prefix() : set_prefix(), name)));
    if (!element)
      element = add_private(list, brand, name, PRIVATE_ACCESSOR, TSV_UNDEFINED);
    if (kind == 2)
      element->accessor.get = function;
    else
      element->accessor.set = function;
  } else {
    set_function_initial_name(fn, key);
    add_private(list, brand, name, PRIVATE_METHOD, function);
  }
  return home;
}

tsv tsllvm_rt_class_field(tsv brand, tsv key, tsv initializer, uint64_t mode) {
  tsclass *class = as_function(brand)->class;
  if (class->field_count == class->field_capacity) {
    class->field_capacity =
        class->field_capacity ? class->field_capacity * 2 : 4;
    class->fields =
        xrealloc(class->fields, class->field_capacity * sizeof *class->fields);
    heap_charge_allocation(class->field_capacity * sizeof *class->fields);
  }
  bool literal = (mode & CLASS_FIELD_LITERAL) || initializer == TSV_UNDEFINED;
  if (!literal)
    tsllvm_rt_home_set(initializer, class->prototype);
  class->fields[class->field_count++] = (tsclassfield){
      as_str(key), initializer, mode & CLASS_FIELD_PRIVATE, literal};
  class->initial_layout = NULL;
  class->initial_layout_known = false;
  return brand;
}

static tsv define_field_value(tsv receiver, tsv brand, tsstr *key, tsv value,
                              bool private) {
  if (value == TSV_EXCEPTION)
    return value;
  if (private) {
    tsprivate element = {.brand = brand,
                         .key = key,
                         .kind = PRIVATE_FIELD,
                         .value = value,
                         .accessor = {TSV_UNDEFINED, TSV_UNDEFINED}};
    return install_private(receiver, &element);
  }
  return define_own_or_throw(
      receiver, key,
      (requested_descriptor){.present = HAS_VALUE | DATA_PROPERTY,
                             .flags = DATA_PROPERTY,
                             .value = value});
}

static tsv define_field(tsv receiver, tsv brand, tsstr *key, tsv initializer,
                        bool private) {
  tsv value = TSV_UNDEFINED;
  if (initializer != TSV_UNDEFINED) {
    tsv name = from_str(key);
    value = enter_callable(initializer, receiver, &name, 1, TSV_UNDEFINED);
  }
  return define_field_value(receiver, brand, key, value, private);
}

tsv tsllvm_rt_class_static(tsv brand, tsv key, tsv initializer, uint64_t mode) {
  if (initializer != TSV_UNDEFINED)
    tsllvm_rt_home_set(initializer, brand);
  if (mode == 2)
    return enter_callable(initializer, brand, NULL, 0, TSV_UNDEFINED);
  return define_field(brand, brand, as_str(key), initializer, mode == 1);
}

static bool predict_class_layout(void) {
  static int enabled;
  if (!enabled)
    enabled = getenv("TSLLVM_DISABLE_CLASS_LAYOUT_PREDICTION") ? -1 : 1;
  return enabled > 0;
}

static void reserve_class_slots(tsproperties *properties, uint32_t slots) {
  if (slots <= properties->capacity)
    return;
  if (slots <=
      sizeof properties->inline_slots / sizeof *properties->inline_slots) {
    properties->slots = properties->inline_slots;
    properties->capacity =
        sizeof properties->inline_slots / sizeof *properties->inline_slots;
    return;
  }
  uint32_t capacity = 8;
  while (capacity < slots)
    capacity *= 2;
  properties->slots =
      heap_alloc_layout(capacity * sizeof *properties->slots, HEAP_LEAF);
  properties->capacity = capacity;
}

static tsshape *class_initial_layout(tsclass *class) {
  if (class->initial_layout_known)
    return class->initial_layout;
  tsshape *shape = &empty_shape;
  while (shape->count < class->field_count && shape->count < SHAPE_LIMIT) {
    const tsclassfield *field = &class->fields[shape->count];
    if (field->private || !field->literal)
      break;
    uint32_t i = 0;
    while (i < shape->count && !str_eq(shape->fields[i].key, field->key))
      ++i;
    if (i != shape->count)
      break;
    tsshape *next = transition(
        shape, i,
        (tsproperty){field->key, DATA_PROPERTY, field_for(field->initializer)});
    if (!next)
      break;
    shape = next;
  }
  class->initial_layout = shape->count ? shape : NULL;
  class->initial_layout_known = true;
  return class->initial_layout;
}

static tsv initialize_instance(tsv receiver, tsv brand, bool fresh) {
  tsclass *class = as_function(brand)->class;
  for (const tsprivate *m = class->methods; m; m = m->next)
    if (install_private(receiver, m) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  size_t i = 0;
  if (fresh && predict_class_layout()) {
    // A fresh base receiver cannot escape before the first initializer runs.
    // Install only the distinct public fields with literal initializers.
    const tsshape *shape = class_initial_layout(class);
    if (shape) {
      tsobject *obj = as_object(receiver);
      reserve_class_slots(&obj->properties, shape->count);
      for (; i < shape->count; ++i)
        obj->properties.slots[i] =
            encode_field(shape->fields[i].field, class->fields[i].initializer);
      obj->header.shape_id = shape->id;
      obj->properties.count = shape->count;
    }
  }
  for (; i < class->field_count; ++i) {
    const tsclassfield *field = &class->fields[i];
    tsv result = field->literal
                     ? define_field_value(receiver, brand, field->key,
                                          field->initializer, field->private)
                     : define_field(receiver, brand, field->key,
                                    field->initializer, field->private);
    if (result == TSV_EXCEPTION)
      return result;
  }
  return receiver;
}

tsv tsllvm_rt_private_has(tsv receiver, tsv brand, tsv key) {
  if (!is_object(receiver))
    return PROPERTY_ERROR(ascii("Cannot use 'in' operator to search for '"),
                          as_str(key), ascii("' in "),
                          diagnostic_value(receiver));
  return from_bool(find_private(as_object(receiver)->private_elements, brand,
                                as_str(key)) != NULL);
}

static tsv missing_private(tsv brand, tsstr *key, bool write) {
  const tsprivate *method =
      find_private(as_function(brand)->class->methods, brand, key);
  const char *prefix = "Receiver must be an instance of class ";
  if (!method) {
    method = find_private(as_object(brand)->private_elements, brand, key);
    prefix = "Receiver must be class ";
  }
  if (method && method->kind != PRIVATE_FIELD) {
    tsstr *name = as_str(as_function(brand)->name);
    return PROPERTY_ERROR(ascii(prefix), name->len ? name : ascii("anonymous"));
  }
  const char *operation =
      write ? "Cannot write private member " : "Cannot read private member ";
  const char *reason = write ? " to an object whose class did not declare it"
                             : " from an object whose class did not declare it";
  return PROPERTY_ERROR(ascii(operation), key, ascii(reason));
}

tsv tsllvm_rt_private_get(tsv receiver, tsv brand, tsv key) {
  if (nullish(receiver))
    return property_type_error(receiver, as_str(key),
                               "Cannot read properties of ", " (reading '");
  tsprivate *element = is_object(receiver)
                           ? find_private(as_object(receiver)->private_elements,
                                          brand, as_str(key))
                           : NULL;
  if (!element)
    return missing_private(brand, as_str(key), false);
  if (element->kind != PRIVATE_ACCESSOR)
    return element->value;
  tsv getter = element->accessor.get;
  if (getter == TSV_UNDEFINED)
    return PROPERTY_ERROR(ascii("'"), as_str(key),
                          ascii("' was defined without a getter"));
  return enter_callable(getter, receiver, NULL, 0, TSV_UNDEFINED);
}

tsv tsllvm_rt_private_set(tsv receiver, tsv brand, tsv key, tsv value) {
  if (nullish(receiver))
    return property_type_error(receiver, as_str(key),
                               "Cannot set properties of ", " (setting '");
  tsprivate *element = is_object(receiver)
                           ? find_private(as_object(receiver)->private_elements,
                                          brand, as_str(key))
                           : NULL;
  if (!element)
    return missing_private(brand, as_str(key), true);
  if (element->kind == PRIVATE_METHOD)
    return PROPERTY_ERROR(ascii("Private method '"), as_str(key),
                          ascii("' is not writable"));
  if (element->kind == PRIVATE_FIELD) {
    element->value = value;
  } else {
    tsv setter = element->accessor.set;
    if (setter == TSV_UNDEFINED)
      return PROPERTY_ERROR(ascii("'"), as_str(key),
                            ascii("' was defined without a setter"));
    if (enter_callable(setter, receiver, &value, 1, TSV_UNDEFINED) ==
        TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
  return value;
}

tsv tsllvm_rt_super_get(tsv receiver, tsv base, tsv key) {
  if (base == TSV_NULL)
    return property_type_error(
        base, is_object(key) ? ascii("#<Object>") : to_string(key),
        "Cannot read properties of ", " (reading '");
  key = tsllvm_rt_property_key(key);
  if (key == TSV_EXCEPTION)
    return key;
  return get_object_property(base, as_str(key), receiver, NULL);
}

tsv tsllvm_rt_super_set(tsv receiver, tsv base, tsv key, tsv value,
                        uint64_t strict) {
  return assign_property(base, receiver, key, value, strict);
}

tsv tsllvm_rt_super_delete(tsv key) {
  (void)key;
  return throw_error_wtf8(REFERENCE_ERROR, "Unsupported reference to 'super'",
                          32);
}

tsv tsllvm_rt_constructor_this(tsv value) {
  if (value != TSV_HOLE)
    return value;
  static const char message[] =
      "Must call super constructor in derived class before accessing 'this' or "
      "returning from derived constructor";
  return throw_error_wtf8(REFERENCE_ERROR, message, sizeof message - 1);
}

tsv tsllvm_rt_constructor_return(tsv receiver, tsv value) {
  if (is_object(value))
    return value;
  if (value == TSV_UNDEFINED)
    return tsllvm_rt_constructor_this(receiver);
  type_error("Derived constructors may only return object or undefined");
  return TSV_EXCEPTION;
}

static tsv construct(tsv callee, tsv new_target, const tsv *args,
                     uint64_t count);

static tsv construct_super(tsv base, tsv constructor, tsv new_target,
                           const tsv *args, uint64_t count) {
  if (is_constructor(base))
    return construct(base, new_target, args, count);
  tsstr *name = as_str(as_function(constructor)->name);
  tsstr *base_name =
      base == function_prototype ? ascii("null") : diagnostic_value(base);
  return PROPERTY_ERROR(ascii("Super constructor "), base_name,
                        name->len ? ascii(" of ")
                                  : ascii(" of anonymous class"),
                        name, ascii(" is not a constructor"));
}

tsv tsllvm_rt_super_call(tsv base, tsv constructor, tsv new_target,
                         tsv *receiver, const tsv *args, uint64_t count) {
  tsv value = construct_super(base, constructor, new_target, args, count);
  if (value == TSV_EXCEPTION)
    return value;
  if (*receiver != TSV_HOLE) {
    static const char message[] = "Super constructor may only be called once";
    return throw_error_wtf8(REFERENCE_ERROR, message, sizeof message - 1);
  }
  *receiver = value;
  return initialize_instance(value, constructor, false);
}

static tsv construct_body(tsv callee, tsv new_target, const tsv *args,
                          uint64_t count) {
  tsfunction *fn = as_function(callee);
  if (fn->construct)
    return fn->construct(callee, TSV_UNDEFINED, args, count, new_target);
  if (fn->code == error_call || fn->code == array_call)
    return fn->code(callee, TSV_UNDEFINED, args, count, new_target);

  tsclass *class = fn->class;
  if (class && class->derived) {
    if (class->body)
      return class->body(callee, TSV_HOLE, args, count, new_target);
    tsv value = construct_super(tsllvm_rt_home_base(callee), callee, new_target,
                                args, count);
    return value == TSV_EXCEPTION ? value
                                  : initialize_instance(value, callee, false);
  }

  tsv proto = CONSTRUCTOR_PROTOTYPE(new_target, object_prototype);
  if (proto == TSV_EXCEPTION)
    return proto;
  tsv receiver = object_new(proto, TSV_HEAP_OBJECT);
  tsclass *allocation = as_function(new_target)->class;
  tsproperties *properties = &as_object(receiver)->properties;
  // Predict storage capacity from the previous construction of this newTarget.
  // The receiver still starts empty: field visibility, order and layout changes
  // must follow the actual constructor execution.
  if (allocation && predict_class_layout() &&
      allocation->predicted_prototype == proto &&
      allocation->predicted_layout) {
    uint32_t slots = allocation->predicted_layout->count;
    if (slots >
        sizeof properties->inline_slots / sizeof *properties->inline_slots)
      reserve_class_slots(properties, slots);
  }
  if (class && initialize_instance(receiver, callee, true) == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  tscode body = class ? class->body : fn->code;
  tsv result =
      body ? body(callee, receiver, args, count, new_target) : TSV_UNDEFINED;
  return result == TSV_EXCEPTION || is_object(result) ? result : receiver;
}

static tsv construct(tsv callee, tsv new_target, const tsv *args,
                     uint64_t count) {
  if (!RT_LINKED(TSLLVM_LINK_REALMS))
    return construct_body(callee, new_target, args, count);
  tsrealm *saved = enter_realm(as_function(callee)->realm);
  tsv result = construct_body(callee, new_target, args, count);
  leave_realm(saved);
  return result;
}

tsv tsllvm_rt_construct(tsv callee, const tsv *args, uint64_t count,
                        const uint8_t *label, int64_t length) {
  if (!is_constructor(callee))
    return PROPERTY_ERROR(str_from_wtf8(label, (size_t)length),
                          ascii(" is not a constructor"));
  tsv result = construct(callee, callee, args, count);
  tsclass *class = as_function(callee)->class;
  if (class && predict_class_layout() && is_plain_object(result) &&
      as_object(result)->header.shape_id != DICTIONARY_SHAPE) {
    class->predicted_prototype = as_object(result)->properties.prototype;
    class->predicted_layout = shape_of(as_object(result));
  }
  return result;
}
