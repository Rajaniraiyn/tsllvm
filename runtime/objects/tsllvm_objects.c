// Included by tsllvm_rt.c. All objects share the same property storage,
// including functions and Errors. A shape keeps its ID for its lifetime.
#define DICTIONARY_SHAPE UINT32_MAX
#define SHAPE_LIMIT 16

struct tsproperty {
  tsstr *key;
  uint8_t flags;
  tsfield field;
};

typedef struct tsshape {
  struct tsshape *transitions;
  struct tsshape *sibling;
  uint32_t id;
  uint32_t changed;
  uint32_t count;
  tsproperty fields[];
} tsshape;

typedef struct tsaccessor {
  tsv get, set;
} tsaccessor;

typedef struct {
  const char *name;
  uint64_t arity;
  tscode entry;
  tsv value;
} tsnative_method;

static tsv materialize_native(tsnative_method *method);

#include "tsllvm_shape_table.c"

static void init_intrinsics(void);
static void init_core_intrinsics(void);
static tsv box_primitive(tsv value);
static tsv to_object(tsv value);
static tsv primitive_prototype(tsv value);
static uint32_t array_index(tsstr *key);
static tsstr *symbol_description_string(tsstr *symbol);
static tsstr *well_known_toPrimitive(void);
static tsstr *well_known_toStringTag(void);
static tsstr *well_known_species(void);
static tsstr *well_known_hasInstance(void);
static tsstr *well_known_match(void);
static tsstr *well_known_iterator(void);
static tsv is_regexp_value(tsv value);
static void init_function(tsv function);

STATIC_STR(key_name, "name")
STATIC_STR(key_message, "message")
STATIC_STR(key_cause, "cause")
STATIC_STR(key_error, "error")
STATIC_STR(key_suppressed, "suppressed")
STATIC_STR(key_stack_trace_limit, "stackTraceLimit")
STATIC_STR(get_prefix, "get ")
STATIC_STR(set_prefix, "set ")
STATIC_STR(key_length, "length")
STATIC_STR(key_prototype, "prototype")
STATIC_STR(key_constructor, "constructor")
STATIC_STR(key_proto, "__proto__")
STATIC_STR(key_valueof, "valueOf")
STATIC_STR(key_tostring, "toString")
STATIC_STR(native_source, "function () { [native code] }")
STATIC_STR(empty_string, "")

static tsv boxed_object(const void *pointer) {
  tsv result = (uintptr_t)pointer;
#if !TSV_USE_JSC
  result |= TSV_NANBOX_OBJECT;
#endif
  return result;
}

static tsv object_new(tsv prototype, tsheapkind kind) {
  tsobject *obj = heap_alloc_layout(sizeof *obj, HEAP_OBJECT);
  *obj = (tsobject){.header = {0, 0, kind},
                    .properties = {.prototype = prototype}};
  tsv value = (uintptr_t)obj;
#if !TSV_USE_JSC
  value |= kind == TSV_HEAP_ERROR ? TSV_NANBOX_ERROR : TSV_NANBOX_OBJECT;
#endif
  return value;
}

static tsshape *shape_of(const tsobject *obj) {
  uint32_t id = obj->header.shape_id;
  return id ? shapes[shape_slot(id) - 1].shape : &empty_shape;
}

static const tsproperty *fields_of(const tsobject *obj) {
  return obj->properties.dictionary ? obj->properties.dictionary
                                    : shape_of(obj)->fields;
}

static tsshape *transition(tsshape *old, uint32_t index, tsproperty prop) {
  for (tsshape *next = old->transitions; next; next = next->sibling) {
    if (next->changed != index)
      continue;
    const tsproperty *p = &next->fields[index];
    if (p->flags == prop.flags && p->field == prop.field &&
        str_eq(p->key, prop.key))
      return next;
  }
  uint32_t id = claim_shape_id();
  if (!id)
    return NULL;
  uint32_t count = old->count + (index == old->count);
  tsshape *next = heap_alloc_layout(sizeof *next + count * sizeof *next->fields,
                                    HEAP_SHAPE);
  *next = (tsshape){
      .sibling = old->transitions, .id = id, .changed = index, .count = count};
  if (old->count)
    memcpy(next->fields, old->fields, old->count * sizeof *next->fields);
  next->fields[index] = prop;
  old->transitions = next;
  shapes[shape_slot(id) - 1].shape = next;
  return next;
}

static tsfield field_for(tsv value) {
  if (is_num(value)) {
    double d = to_d(value);
    if (d >= INT32_MIN && d <= INT32_MAX && trunc(d) == d &&
        (d != 0 || !signbit(d)))
      return FIELD_I32;
    return FIELD_F64;
  }
  if (is_str(value))
    return FIELD_ACYCLIC;
  if (is_object(value))
    return FIELD_HEAP;
  return FIELD_TAGGED;
}

static tsfield widen(tsfield from, tsfield to) {
  if (from == to)
    return from;
  if (from <= FIELD_F64 && to <= FIELD_F64)
    return FIELD_F64;
  if ((from == FIELD_ACYCLIC && to == FIELD_HEAP) ||
      (from == FIELD_HEAP && to == FIELD_ACYCLIC))
    return FIELD_HEAP;
  return FIELD_TAGGED;
}

static uint64_t encode_field(tsfield field, tsv value) {
  switch (field) {
  case FIELD_I32:
    return (uint32_t)(int32_t)to_d(value);
  case FIELD_F64:
    return value - TSV_DOUBLE_OFFSET;
  case FIELD_ACYCLIC:
  case FIELD_HEAP:
    return value & TSV_POINTER_MASK;
  case FIELD_TAGGED:
    return value;
  }
  abort();
}

static tsv decode_field(tsfield field, uint64_t bits) {
  switch (field) {
  case FIELD_I32:
    return from_d((int32_t)(uint32_t)bits);
  case FIELD_F64:
    return tsv_encode_double_bits(bits, TSV_DOUBLE_OFFSET);
  case FIELD_ACYCLIC:
    return from_str((tsstr *)(uintptr_t)bits);
  case FIELD_HEAP:
#if !TSV_USE_JSC
    switch (((const tsheapheader *)(uintptr_t)bits)->kind) {
    case TSV_HEAP_STRING:
      return bits | TSV_NANBOX_STRING;
    case TSV_HEAP_FUNCTION:
    case TSV_HEAP_CALLABLE_PROXY:
      return bits | TSV_NANBOX_FUNCTION;
    case TSV_HEAP_BIGINT:
      return bits | TSV_NANBOX_BIGINT;
    case TSV_HEAP_ERROR:
      return bits | TSV_NANBOX_ERROR;
    default:
      return bits | TSV_NANBOX_OBJECT;
    }
#endif
    return bits;
  case FIELD_TAGGED:
    return bits;
  }
  abort();
}

static uint32_t key_hash(const tsstr *key) {
  uint32_t hash = 2166136261u;
  if (symbol_key(key)) {
    hash = (uintptr_t)key >> 3;
  } else {
    for (uint32_t i = 0; i < key->len; i++)
      hash = (hash ^ key->units[i]) * 16777619u;
  }
  return hash;
}

static size_t dictionary_index(const tsproperties *p, const tsstr *key) {
  size_t mask = (size_t)p->capacity * 2 - 1;
  size_t i = key_hash(key) & mask;
  while (p->dictionary_indices[i] &&
         !str_eq(p->dictionary[p->dictionary_indices[i] - 1].key, key))
    i = (i + 1) & mask;
  return i;
}

static void index_dictionary(tsproperties *p) {
  memset(p->dictionary_indices, 0,
         (size_t)p->capacity * 2 * sizeof *p->dictionary_indices);
  for (uint32_t i = 0; i < p->count; i++) {
    size_t index = dictionary_index(p, p->dictionary[i].key);
    p->dictionary_indices[index] = i + 1;
  }
}

static uint32_t own_index(const tsobject *obj, tsstr *key) {
  const tsproperties *p = &obj->properties;
  if (p->dictionary)
    return p->dictionary_indices[dictionary_index(p, key)] - 1;
  const tsproperty *fields = fields_of(obj);
  for (uint32_t i = 0; i < obj->properties.count; i++)
    if (str_eq(fields[i].key, key))
      return i;
  return UINT32_MAX;
}

static void reserve_slots(tsproperties *p) {
  if (p->count < p->capacity)
    return;
  if (!p->capacity) {
    p->slots = p->inline_slots;
    p->capacity = sizeof p->inline_slots / sizeof *p->inline_slots;
    return;
  }
  if (p->capacity > UINT32_MAX / 2)
    fatal("too many object properties");
  uint32_t cap = p->capacity * 2;
  uint64_t *slots = heap_alloc_layout(cap * sizeof *slots, HEAP_LEAF);
  if (p->count)
    memcpy(slots, p->slots, p->count * sizeof *slots);
  p->slots = slots;
  if (p->dictionary) {
    tsproperty *fields = heap_alloc_layout(cap * sizeof *fields, HEAP_LEAF);
    memcpy(fields, p->dictionary, p->count * sizeof *fields);
    p->dictionary = fields;
    p->dictionary_indices = heap_alloc_layout(
        (size_t)cap * 2 * sizeof *p->dictionary_indices, HEAP_LEAF);
  }
  p->capacity = cap;
  if (p->dictionary)
    index_dictionary(p);
}

static void use_dictionary(tsobject *obj) {
  tsproperties *p = &obj->properties;
  if (p->dictionary)
    return;
  const tsproperty *fields = fields_of(obj);
  p->dictionary =
      heap_alloc_layout(p->capacity * sizeof *p->dictionary, HEAP_LEAF);
  memcpy(p->dictionary, fields, p->count * sizeof *fields);
  p->dictionary_indices = heap_alloc_layout(
      (size_t)p->capacity * 2 * sizeof *p->dictionary_indices, HEAP_LEAF);
  index_dictionary(p);
  obj->header.shape_id = DICTIONARY_SHAPE;
}

#include "tsllvm_watchpoints.c"

static void define(tsobject *obj, tsstr *key, uint64_t value, uint8_t flags) {
  tsproperties *p = &obj->properties;
  uint32_t i = own_index(obj, key);
  tsfield field = flags & RAW_PROPERTY ? FIELD_TAGGED : field_for(value);
  if (i == UINT32_MAX) {
    if (p->count == SHAPE_LIMIT)
      use_dictionary(obj);
    reserve_slots(p);
    i = p->count;
  } else if (!(flags & RAW_PROPERTY) &&
             !(fields_of(obj)[i].flags & RAW_PROPERTY)) {
    field = widen(fields_of(obj)[i].field, field);
  }
  if (!p->dictionary) {
    tsshape *shape = shape_of(obj);
    if (i == shape->count || flags != shape->fields[i].flags ||
        field != shape->fields[i].field) {
      tsshape *next = transition(shape, i, (tsproperty){key, flags, field});
      if (next)
        obj->header.shape_id = next->id;
      else
        use_dictionary(obj);
    }
  }
  if (p->dictionary) {
    size_t index = dictionary_index(p, key);
    p->dictionary[i] = (tsproperty){key, flags, field};
    p->dictionary_indices[index] = i + 1;
  }
  if (i == p->count)
    ++p->count;
  p->slots[i] = flags & RAW_PROPERTY ? value : encode_field(field, value);
  invalidate_property(obj, key);
}

#include "../arrays/tsllvm_array_elements.c"

static tsv get_own(tsobject *obj, uint64_t i, tsv receiver) {
  if (i == LENGTH_SLOT)
    return from_d(((tsarray *)obj)->length);
  if (i & TYPED_ELEMENT_SLOT)
    return typed_array_read((tsview *)obj, i & ~TYPED_ELEMENT_SLOT);
  if (i & ELEMENT_SLOT)
    return dense_get((tsarray *)obj, (uint32_t)i);
  const tsproperty *field = &fields_of(obj)[i];
  uint64_t bits = obj->properties.slots[i];
  if (field->flags & MAPPED)
    return *(tscell *)(uintptr_t)bits;
  if (field->flags & NATIVE_PROPERTY)
    return materialize_native((tsnative_method *)(uintptr_t)bits);
  if (field->flags & NAMESPACE_EXPORT)
    return ((tsnamespace_reader)(uintptr_t)bits)();
  if (!(field->flags & ACCESSOR))
    return decode_field(field->field, bits);
  tsv getter = ((tsaccessor *)(uintptr_t)bits)->get;
  return getter == TSV_UNDEFINED ? TSV_UNDEFINED
                                 : call_js(getter, receiver, NULL, 0);
}

static tsobject *lookup_property(tsv current, tsstr *key, uint64_t *index,
                                 tsv *exotic) {
  *index = MISSING_SLOT;
  for (; is_object(current);
       current = as_object(current)->properties.prototype) {
    tsobject *obj = as_object(current);
    if (proxy_kind(obj->header.kind)) {
      if (exotic)
        *exotic = current;
      return NULL;
    }
    if (is_function(current))
      init_function(current);
    *index = own_slot_with_index_miss(obj, key, INTEGER_INDEX_BARRIER);
    if (*index != MISSING_SLOT)
      return *index == INTEGER_INDEX_BARRIER ? NULL : obj;
  }
  return NULL;
}

static tsobject *lookup(tsv current, tsstr *key, uint64_t *index) {
  return lookup_property(current, key, index, NULL);
}

static bool may_have_property(tsv receiver, tsstr *key) {
  uint64_t slot;
  tsv exotic = TSV_UNDEFINED;
  return lookup_property(receiver, key, &slot, &exotic) ||
         (RT_LINKED(TSLLVM_LINK_PROXY) && exotic != TSV_UNDEFINED);
}

#include "tsllvm_property_plan.c"

static tsv get_property_with_plan(tsv base, tsstr *key, tsv receiver,
                                  uint64_t *cache, bool skip_missing,
                                  bool *observable,
                                  tsliteral_read_cache *literal_cache,
                                  const uint64_t *atom) {
  tsobject *obj = cache ? as_object(base) : NULL;
  if (cache && property_plan_matches(obj, *cache)) {
    uint32_t slot = property_plan_slot(*cache);
    if (str_eq(fields_of(obj)[slot].key, key))
      return get_own(obj, slot, receiver);
  }
  uint64_t slot;
  tsv exotic = TSV_UNDEFINED;
  tsobject *holder = lookup_property(base, key, &slot, &exotic);
  if (RT_LINKED(TSLLVM_LINK_PROXY) && exotic != TSV_UNDEFINED) {
    if (observable)
      *observable = true;
    if (skip_missing) {
      tsv found = PROXY_DISPATCH(exotic, HAS, .key = key);
      if (found != TSV_TRUE)
        return found == TSV_FALSE ? TSV_HOLE : found;
      // Get starts at the original base. The has trap can change its chain.
      return get_property_with_plan(base, key, receiver, NULL, false,
                                    observable, NULL, NULL);
    }
    return PROXY_DISPATCH(exotic, GET, .key = key, .receiver = receiver);
  }
  if (!holder)
    return skip_missing ? TSV_HOLE : TSV_UNDEFINED;
  if (cache && holder == obj && slot < ELEMENT_SLOT &&
      obj->header.shape_id != DICTIONARY_SHAPE)
    *cache = property_plan(obj, slot);
  if (literal_cache)
    record_literal_property(literal_cache, as_object(base), holder, slot, atom);
  if (observable && (slot_flags(holder, slot) & (ACCESSOR | NAMESPACE_EXPORT)))
    *observable = true;
  return get_own(holder, slot, receiver);
}

static tsv get_property_impl(tsv base, tsstr *key, tsv receiver,
                             uint64_t *cache, bool skip_missing,
                             bool *observable) {
  return get_property_with_plan(base, key, receiver, cache, skip_missing,
                                observable, NULL, NULL);
}

static tsv get_object_property(tsv base, tsstr *key, tsv receiver,
                               uint64_t *cache) {
  return get_property_impl(base, key, receiver, cache, false, NULL);
}

static tsv get_property(tsv receiver, tsstr *key) {
  tsv base = is_object(receiver) ? receiver : primitive_prototype(receiver);
  return get_object_property(base, key, receiver, NULL);
}

static tsv has_property(tsv object, tsstr *key) {
  uint64_t slot;
  tsv exotic = TSV_UNDEFINED;
  tsobject *holder = lookup_property(object, key, &slot, &exotic);
  if (RT_LINKED(TSLLVM_LINK_PROXY) && exotic != TSV_UNDEFINED)
    return PROXY_DISPATCH(exotic, HAS, .key = key);
  return from_bool(holder != NULL);
}

static tsv ordinary_to_primitive(tsv v, bool string_first);

static tsv object_to_primitive(tsv v, bool string_first, bool default_hint) {
  tsv conversion = get_property(v, well_known_toPrimitive());
  if (conversion == TSV_EXCEPTION)
    return conversion;
  if (conversion != TSV_UNDEFINED && conversion != TSV_NULL) {
    if (!is_function(conversion)) {
      type_error("Cannot convert object to primitive value");
      return TSV_EXCEPTION;
    }
    const char *hint = default_hint   ? "default"
                       : string_first ? "string"
                                      : "number";
    tsv arg = from_str(str_from_ascii(hint, strlen(hint)));
    tsv result = enter_callable(conversion, v, &arg, 1, TSV_UNDEFINED);
    if (!is_object(result))
      return result;
    type_error("Cannot convert object to primitive value");
    return TSV_EXCEPTION;
  }
  return ordinary_to_primitive(v, string_first);
}

static tsv ordinary_to_primitive(tsv v, bool string_first) {
  tsstr *methods[] = {key_valueof(), key_tostring()};
  for (unsigned i = 0; i < 2; i++) {
    tsv method = get_property(v, methods[i ^ string_first]);
    if (method == TSV_EXCEPTION)
      return method;
    if (!is_function(method))
      continue;
    tsv result = enter_callable(method, v, NULL, 0, TSV_UNDEFINED);
    if (!is_object(result))
      return result;
  }
  type_error("Cannot convert object to primitive value");
  return TSV_EXCEPTION;
}

static tsv object_valueof(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          tsv new_target __attribute__((unused))) {
  (void)self;
  (void)args;
  (void)n;
  return is_object(receiver) ? receiver : box_primitive(receiver);
}

STATIC_STR(null_string, "[object Null]")
STATIC_STR(undefined_string, "[object Undefined]")

static tsv object_tostring(tsv self, tsv receiver, const tsv *args, uint64_t n,
                           tsv new_target __attribute__((unused))) {
  (void)self;
  (void)args;
  (void)n;
  if (receiver == TSV_UNDEFINED)
    return from_str(undefined_string());
  if (receiver == TSV_NULL)
    return from_str(null_string());
  tsv raw = is_object(receiver) && as_object(receiver)->has_wrapped
                ? as_object(receiver)->wrapped
                : receiver;
  bool arguments =
      is_object(receiver) && as_object(receiver)->properties.arguments;
  tsv array = is_array_exotic(receiver, "Object.prototype.toString");
  if (array == TSV_EXCEPTION)
    return array;
  const char *fallback = array == TSV_TRUE                     ? "Array"
                         : arguments                           ? "Arguments"
                         : is_regexp(receiver)                 ? "RegExp"
                         : is_date(receiver)                   ? "Date"
                         : is_error(receiver)                  ? "Error"
                         : is_function(receiver)               ? "Function"
                         : is_str(raw)                         ? "String"
                         : is_num(raw)                         ? "Number"
                         : raw == TSV_TRUE || raw == TSV_FALSE ? "Boolean"
                                                               : "Object";
  tsv tag = get_property(receiver, well_known_toStringTag());
  if (tag == TSV_EXCEPTION)
    return tag;
  tsstr *name =
      is_str(tag) ? as_str(tag) : str_from_ascii(fallback, strlen(fallback));
  tsstr *prefix = str_concat(str_from_ascii("[object ", 8), name);
  tsstr *result = prefix ? str_concat(prefix, str_from_ascii("]", 1)) : NULL;
  return result ? from_str(result) : TSV_EXCEPTION;
}

static tsv bound_target(tsv function);

static tsrealm *get_function_realm(tsv function) {
  if (!RT_LINKED(TSLLVM_LINK_REALMS) && !RT_LINKED(TSLLVM_LINK_PROXY))
    return &primary_realm;
  while (is_function(function)) {
    if (is_proxy(function)) {
      function = *proxy_target_slot(function);
      if (function == TSV_NULL) {
        proxy_revoked_error("getPrototypeOf");
        return NULL;
      }
      continue;
    }
    tsv bound = bound_target(function);
    if (bound == TSV_UNDEFINED)
      return RT_LINKED(TSLLVM_LINK_REALMS) ? as_function(function)->realm
                                           : &primary_realm;
    function = bound;
  }
  return current_realm();
}

static tsv prototype_from_constructor(tsv constructor, size_t offset,
                                      const tsv *primary,
                                      void (*initialize)(void)) {
  tsv prototype = get_property(constructor, key_prototype());
  if (is_object(prototype) || prototype == TSV_EXCEPTION)
    return prototype;
  tsrealm *realm = get_function_realm(constructor);
  if (!realm)
    return TSV_EXCEPTION;
  tsrealm *saved = enter_realm(realm);
  initialize();
  leave_realm(saved);
  return realm == &primary_realm ? *primary : *(tsv *)((char *)realm + offset);
}

#define LAZY_CONSTRUCTOR_PROTOTYPE(constructor, prototype, initialize)         \
  prototype_from_constructor(constructor,                                      \
                             offsetof(tsrealm, state_##prototype),             \
                             &primary_##prototype, initialize)
#define CONSTRUCTOR_PROTOTYPE(constructor, prototype)                          \
  prototype_from_constructor(constructor,                                      \
                             offsetof(tsrealm, state_##prototype),             \
                             &primary_##prototype, init_intrinsics)

static tsv function_tostring(tsv self, tsv receiver, const tsv *args,
                             uint64_t n,
                             tsv new_target __attribute__((unused))) {
  (void)self;
  (void)args;
  (void)n;
  if (is_function(receiver))
    return as_function(receiver)->source;
  type_error("Function.prototype.toString requires that 'this' be a Function");
  return TSV_EXCEPTION;
}

STATIC_STR(colon_space, ": ")
STATIC_STR(error_name, "Error")

static tsv error_tostring(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          tsv new_target __attribute__((unused))) {
  (void)self;
  (void)args;
  (void)n;
  if (!is_object(receiver)) {
    type_error(
        "Method Error.prototype.toString called on incompatible receiver");
    return TSV_EXCEPTION;
  }
  tsv name_value = get_property(receiver, key_name());
  if (name_value == TSV_EXCEPTION)
    return name_value;
  tsstr *name =
      name_value == TSV_UNDEFINED ? error_name() : to_string(name_value);
  if (!name)
    return TSV_EXCEPTION;
  tsv msg_value = get_property(receiver, key_message());
  if (msg_value == TSV_EXCEPTION)
    return msg_value;
  tsstr *message =
      msg_value == TSV_UNDEFINED ? empty_string() : to_string(msg_value);
  if (!message)
    return TSV_EXCEPTION;
  if (!name->len)
    return from_str(message);
  if (!message->len)
    return from_str(name);
  tsstr *prefix = str_concat(name, colon_space());
  tsstr *result = prefix ? str_concat(prefix, message) : NULL;
  return result ? from_str(result) : TSV_EXCEPTION;
}

static tsv get_prototype(tsv object) {
  if (proxy_kind(as_object(object)->header.kind))
    return PROXY_DISPATCH(object, GET_PROTO, 0);
  if (is_function(object))
    init_function(object);
  return as_object(object)->properties.prototype;
}

static tsv proto_get(tsv self, tsv receiver, const tsv *args, uint64_t n,
                     tsv new_target __attribute__((unused))) {
  (void)self;
  (void)args;
  (void)n;
  return is_object(receiver) ? get_prototype(receiver)
                             : primitive_prototype(receiver);
}

static tsv set_prototype_impl(tsv receiver, tsv prototype, tsv *ordinary) {
  if (!is_object(receiver) || !(is_object(prototype) || prototype == TSV_NULL))
    return TSV_TRUE;
  if (proxy_kind(as_object(receiver)->header.kind))
    return PROXY_DISPATCH(receiver, SET_PROTO, .data = prototype,
                          .out = ordinary);
  if (ordinary)
    *ordinary = receiver;
  if (as_object(receiver)->properties.module_namespace)
    return from_bool(prototype == TSV_NULL);
  if (is_function(receiver))
    init_function(receiver);
  if (as_object(receiver)->properties.prototype == prototype)
    return TSV_TRUE;
  if (as_object(receiver)->properties.immutable_prototype ||
      as_object(receiver)->properties.nonextensible)
    return TSV_FALSE;
  for (tsv p = prototype; is_object(p);
       p = as_object(p)->properties.prototype) {
    if (proxy_kind(as_object(p)->header.kind))
      break;
    if (is_function(p))
      init_function(p);
    if (p == receiver)
      return TSV_FALSE;
  }
  as_object(receiver)->properties.prototype = prototype;
  invalidate_property(as_object(receiver), NULL);
  return TSV_TRUE;
}

static tsv set_prototype(tsv receiver, tsv prototype) {
  return set_prototype_impl(receiver, prototype, NULL);
}

static tsv proto_set(tsv self, tsv receiver, const tsv *args, uint64_t n,
                     tsv new_target __attribute__((unused))) {
  (void)self;
  tsv ordinary = TSV_UNDEFINED;
  tsv result =
      set_prototype_impl(receiver, tsllvm_rt_arg(args, n, 0), &ordinary);
  if (result == TSV_EXCEPTION)
    return result;
  if (result == TSV_FALSE) {
    if (RT_LINKED(TSLLVM_LINK_PROXY) && ordinary == TSV_UNDEFINED)
      return proxy_falsish(PROXY_SET_PROTO, NULL);
    type_error("Cyclic __proto__ value");
    return TSV_EXCEPTION;
  }
  return TSV_UNDEFINED;
}

static void init_function(tsv function) {
  tsfunction *fn = as_function(function);
  if (fn->object.properties.prototype)
    return;
  tsrealm *saved = enter_realm(fn->realm);
  init_intrinsics();
  fn->object.properties.prototype = function_prototype;
  define(&fn->object, key_length(), from_d((double)fn->arity), CONFIGURABLE);
  define(&fn->object, key_name(), fn->name, CONFIGURABLE);
  if (fn->ordinary) {
    tsv proto = object_new(object_prototype, TSV_HEAP_OBJECT);
    define(as_object(proto), key_constructor(), function,
           WRITABLE | CONFIGURABLE);
    define(&fn->object, key_prototype(), proto, WRITABLE);
  }
  leave_realm(saved);
}

// Assign the inferred name before the function is exposed to JS.
static void set_function_initial_name(tsfunction *function, tsv name) {
  function->name = name;
  if (function->object.properties.prototype)
    define(&function->object, key_name(), name, CONFIGURABLE);
}

static tsv native(tscode code, const char *name, uint64_t arity) {
  char text[96];
  int len =
      snprintf(text, sizeof text, "function %s() { [native code] }", name);
  return tsllvm_rt_closure(code, from_str(str_from_ascii(name, strlen(name))),
                           from_str(str_from_ascii(text, len)), arity, 0, 0);
}

static void builtin_accessor_with_attrs(tsv owner, tsstr *key, tsv get, tsv set,
                                        unsigned attrs) {
  tsaccessor *accessor = heap_alloc_layout(sizeof *accessor, HEAP_ACCESSOR);
  *accessor = (tsaccessor){get, set};
  define(as_object(owner), key, (uintptr_t)accessor, ACCESSOR | attrs);
}

static void builtin_accessor(tsv owner, tsstr *key, tsv get, tsv set) {
  builtin_accessor_with_attrs(owner, key, get, set, CONFIGURABLE);
}

static void builtin_getter(tsv owner, tsstr *key, tscode code,
                           const char *name) {
  builtin_accessor(owner, key, native(code, name, 0), TSV_UNDEFINED);
}

static tsv materialize_native(tsnative_method *method) {
  if (!method->value) {
    // Only primary-realm slots use shared lazy descriptors.
    tsrealm *saved = enter_realm(&primary_realm);
    method->value = native(method->entry, method->name, method->arity);
    leave_realm(saved);
  }
  return method->value;
}

static tsv empty_function(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          tsv new_target __attribute__((unused))) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)n;
  return TSV_UNDEFINED;
}

static tsv throw_type_error(tsv self, tsv receiver, const tsv *args, uint64_t n,
                            tsv new_target __attribute__((unused))) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)n;
  return type_error(
      "'caller', 'callee', and 'arguments' properties may not be accessed on "
      "strict mode functions or the arguments objects for calls to them");
}

static tsaccessor *restricted_function_accessor(void) {
  tsaccessor *accessor = REALM_STATE(restricted_function_properties);
  if (accessor)
    return accessor;
  tsv thrower = native(throw_type_error, "", 0);
  tsobject *object = as_object(thrower);
  object->properties.prototype = function_prototype;
  define(object, key_length(), from_d(0), 0);
  define(object, key_name(), from_str(empty_string()), 0);
  object->properties.nonextensible = true;

  accessor = heap_alloc_layout(sizeof *accessor, HEAP_ACCESSOR);
  *accessor = (tsaccessor){thrower, thrower};
  REALM_STATE(restricted_function_properties) = accessor;
  return accessor;
}

static void init_intrinsics(void) {
  if (object_prototype)
    return;
  object_prototype = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  as_object(object_prototype)->properties.immutable_prototype = true;
  function_prototype = native(empty_function, "", 0);
  as_object(function_prototype)->properties.prototype = object_prototype;
  if (RT_LINKED(TSLLVM_LINK_OBJECTS)) {
    define(as_object(function_prototype), key_name(), from_str(empty_string()),
           CONFIGURABLE);
    define(as_object(function_prototype), key_length(), from_d(0),
           CONFIGURABLE);
    tsaccessor *accessor = heap_alloc_layout(sizeof *accessor, HEAP_ACCESSOR);
    *accessor = (tsaccessor){native(proto_get, "get __proto__", 0),
                             native(proto_set, "set __proto__", 1)};
    define(as_object(object_prototype), key_proto(), (uintptr_t)accessor,
           ACCESSOR | CONFIGURABLE);
    init_core_intrinsics();
  }
}

#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
static const char *const error_names[ERROR_COUNT] = {
#define ERROR_CONSTRUCTOR(name, kind) [kind] = #name,
#include "../abi/tsllvm_intrinsics.def"
};
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
static tsv make_error_prepare_stack_trace(void);
#ifndef TSLLVM_CONSOLE_COMPILER
static tsv make_error_capture_stack_trace(void);
#endif

static tsv error_is_error(tsv self __attribute__((unused)),
                          tsv receiver __attribute__((unused)), const tsv *args,
                          uint64_t count,
                          tsv new_target __attribute__((unused))) {
  return from_bool(is_error(tsllvm_rt_arg(args, count, 0)));
}

static tsv make_error_is_error(void) {
  return native(error_is_error, "isError", 1);
}

static tsv make_error(unsigned kind, tsv message, tsv options) {
  tsv value = object_new(error_prototypes[kind], TSV_HEAP_ERROR);
  if (message != TSV_UNDEFINED) {
    tsstr *string = to_string(message);
    if (!string)
      return TSV_EXCEPTION;
    define(as_object(value), key_message(), from_str(string),
           WRITABLE | CONFIGURABLE);
  }
  if (is_object(options)) {
    tsv found = has_property(options, key_cause());
    if (found == TSV_EXCEPTION)
      return found;
    if (found == TSV_TRUE) {
      tsv cause = get_property(options, key_cause());
      if (cause == TSV_EXCEPTION)
        return cause;
      define(as_object(value), key_cause(), cause, WRITABLE | CONFIGURABLE);
    }
  }
  return value;
}

static tsv error_constructor(unsigned kind);

static tsv make_suppressed_error(const tsv *args, uint64_t count) {
  tsv value = make_error(SUPPRESSED_ERROR, tsllvm_rt_arg(args, count, 2),
                         TSV_UNDEFINED);
  if (value == TSV_EXCEPTION)
    return value;
  define(as_object(value), key_error(), tsllvm_rt_arg(args, count, 0),
         WRITABLE | CONFIGURABLE);
  define(as_object(value), key_suppressed(), tsllvm_rt_arg(args, count, 1),
         WRITABLE | CONFIGURABLE);
  return value;
}

static tsv error_call(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target __attribute__((unused))) {
  (void)receiver;
  for (unsigned kind = 0; kind < ERROR_COUNT; kind++) {
    if (error_constructors[kind] != self)
      continue;
    tsv proto = error_prototypes[kind];
    if (new_target != TSV_UNDEFINED && new_target != self) {
      tsv candidate = get_property(new_target, key_prototype());
      if (candidate == TSV_EXCEPTION)
        return candidate;
      if (is_object(candidate)) {
        proto = candidate;
      } else {
        tsrealm *realm = get_function_realm(new_target);
        if (!realm)
          return TSV_EXCEPTION;
        tsrealm *saved = enter_realm(realm);
        error_constructor(kind);
        proto = error_prototypes[kind];
        leave_realm(saved);
      }
    }
    tsv result = kind == SUPPRESSED_ERROR
                     ? make_suppressed_error(args, n)
                     : make_error(kind, tsllvm_rt_arg(args, n, 0),
                                  tsllvm_rt_arg(args, n, 1));
    if (result != TSV_EXCEPTION)
      as_object(result)->properties.prototype = proto;
    return result;
  }
  abort();
}

static tsv error_constructor(unsigned kind) {
  if (kind >= ERROR_COUNT)
    abort();
  if (!error_prototypes[kind]) {
    bool base = kind == ERROR;
    tsv parent = base ? 0 : error_constructor(ERROR);
    init_intrinsics();
    tsv proto = object_new(base ? object_prototype : error_prototypes[ERROR],
                           TSV_HEAP_OBJECT);
    tsv constructor = 0;
    tsv name;
    // Primitive-only programs can still throw and coerce an Error. They
    // cannot read its constructor or call it through the prototype.
    if (RT_LINKED(TSLLVM_LINK_OBJECTS)) {
      constructor = native(error_call, error_names[kind],
                           kind == SUPPRESSED_ERROR ? 3 : 1);
      init_function(constructor);
      if (parent)
        as_object(constructor)->properties.prototype = parent;
      name = as_function(constructor)->name;
      define(as_object(proto), key_constructor(), constructor,
             WRITABLE | CONFIGURABLE);
      define(as_object(constructor), key_prototype(), proto, 0);
    } else {
      name = from_str(
          str_from_ascii(error_names[kind], strlen(error_names[kind])));
    }
    define(as_object(proto), key_name(), name, WRITABLE | CONFIGURABLE);
    define(as_object(proto), key_message(), from_str(empty_string()),
           WRITABLE | CONFIGURABLE);
    if (base)
      define(as_object(proto), key_tostring(),
             native(error_tostring, "toString", 0), WRITABLE | CONFIGURABLE);
    if (base && constructor) {
#define ERROR_STATIC_METHOD(name, factory)                                     \
  define(as_object(constructor), str_from_ascii(#name, sizeof(#name) - 1),     \
         factory(), WRITABLE | CONFIGURABLE);
#include "../abi/tsllvm_intrinsics.def"
      define(as_object(constructor), key_stack_trace_limit(), from_d(10),
             WRITABLE | ENUMERABLE | CONFIGURABLE);
    }
    error_prototypes[kind] = proto;
    error_constructors[kind] = constructor;
  }
  return error_constructors[kind];
}

static tsv throw_error_string(unsigned kind, tsv message) {
  tsllvm_rt_raise(make_error(kind, message, TSV_UNDEFINED));
  return TSV_EXCEPTION;
}

static RT_COLD tsv throw_error_wtf8(unsigned kind, const char *message,
                                    size_t length) {
  error_constructor(kind);
  tsstr *text = str_from_wtf8((const uint8_t *)message, length);
  return throw_error_string(kind, from_str(text));
}

static RT_COLD tsv throw_boxed_error(unsigned kind, tsv message) {
  error_constructor(kind);
  return throw_error_string(kind, message);
}

static RT_COLD tsv type_error(const char *message) {
  return throw_error_wtf8(TYPE_ERROR, message, strlen(message));
}

static RT_COLD tsv range_error(const char *message) {
  return throw_error_wtf8(RANGE_ERROR, message, strlen(message));
}

RT_COLD void tsllvm_rt_throw_error(const char *kind, int64_t klen,
                                   const char *msg, int64_t mlen) {
  unsigned index = ERROR;
  for (unsigned candidate = 0; candidate < ERROR_COUNT; ++candidate) {
    const char *name = error_names[candidate];
    if ((size_t)klen == strlen(name) && !memcmp(kind, name, klen)) {
      index = candidate;
      break;
    }
  }
  throw_error_wtf8(index, msg, (size_t)mlen);
}

tsv tsllvm_rt_object_new(void) {
  init_intrinsics();
  return object_new(object_prototype, TSV_HEAP_OBJECT);
}

tsv tsllvm_rt_namespace_new(void) {
  tsv value = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  tsobject *ns = as_object(value);
  // This is slot zero. The loader appends the sorted string exports later.
  define(ns, well_known_toStringTag(),
         from_str(str_from_ascii("Module", sizeof("Module") - 1)), 0);
  ns->properties.module_namespace = true;
  ns->properties.nonextensible = true;
  return value;
}

void tsllvm_rt_namespace_export(tsv object, tsv key, tsnamespace_reader reader,
                                tsv value) {
  tsobject *ns = as_object(object);
  if (!ns->properties.module_namespace)
    fatal("invalid native module namespace");
  define(ns, as_str(key), reader ? (uintptr_t)reader : value,
         ENUMERABLE | WRITABLE | (reader ? NAMESPACE_EXPORT : 0));
}

tsv tsllvm_rt_property_key(tsv key) {
  if (is_object(key))
    key = object_to_primitive(key, true, false);
  if (is_symbol(key) || key == TSV_EXCEPTION)
    return key;
  tsstr *string = to_string(key);
  return string ? from_str(string) : TSV_EXCEPTION;
}

struct requested_descriptor {
  unsigned present, flags;
  tsv value, get, set;
};

enum { HAS_VALUE = 1 << 8, HAS_GET = 1 << 9, HAS_SET = 1 << 10 };

static tsv define_own_or_throw(tsv value, tsstr *key,
                               requested_descriptor desc);

static tsv define_method(tsv target, tsstr *key, tsv function, uint64_t kind,
                         uint8_t flags, bool infer_name) {
  if (infer_name) {
    tsstr *name = key;
    if (symbol_key(key)) {
      if (name->header.shape_id) {
        tsstr *prefix = str_from_ascii("[", 1);
        name = str_concat(prefix, name);
        if (!name)
          return TSV_EXCEPTION;
        name = str_concat(name, str_from_ascii("]", 1));
      } else {
        name = empty_string();
      }
    }
    if (kind == 2 || kind == 3)
      name = str_concat(kind == 2 ? get_prefix() : set_prefix(), name);
    if (!name)
      return TSV_EXCEPTION;
    set_function_initial_name(as_function(function), from_str(name));
  }
  requested_descriptor desc = {.present = ENUMERABLE | CONFIGURABLE,
                               .flags = flags};
  if (kind == 2 || kind == 3) {
    desc.flags &= ~WRITABLE;
    if (kind == 2) {
      desc.present |= HAS_GET;
      desc.get = function;
    } else {
      desc.present |= HAS_SET;
      desc.set = function;
    }
  } else {
    desc.present |= HAS_VALUE | WRITABLE;
    desc.value = function;
  }
  return define_own_or_throw(target, key, desc);
}

tsv tsllvm_rt_object_define(tsv value, tsv key, tsv data, uint64_t mode) {
  uint64_t kind = mode & 3;
  if (kind == 1) {
    set_prototype(value, data);
    return value;
  }
  return define_method(value, as_str(key), data, kind, DATA_PROPERTY, mode & 4);
}

static bool nullish(tsv value) {
  return value == TSV_UNDEFINED || value == TSV_NULL;
}

static RT_COLD tsv property_type_error(tsv value, tsstr *key,
                                       const char *before, const char *after) {
  const char *name = value == TSV_NULL ? "null" : "undefined";
  tsstr *prefix = str_from_ascii(before, strlen(before));
  tsstr *suffix = after ? str_from_ascii(after, strlen(after)) : NULL;
  tsstr *text = str_concat(prefix, str_from_ascii(name, strlen(name)));
  if (text && key)
    text = str_concat(text, suffix);
  if (text && key)
    text = str_concat(text, key);
  if (text && key)
    text = str_concat(text, str_from_ascii("')", 2));
  if (text)
    throw_boxed_error(TYPE_ERROR, from_str(text));
  return TSV_EXCEPTION;
}

static tsstr *ascii(const char *text) {
  return str_from_ascii(text, strlen(text));
}

static RT_COLD void install_builtin_method(tsv owner, const char *name,
                                           tscode code, uint64_t arity) {
  define(as_object(owner), ascii(name), native(code, name, arity),
         WRITABLE | CONFIGURABLE);
}

static tsstr *diagnostic_value(tsv value) {
  if (is_symbol(value))
    return symbol_description_string(as_str(value));
  if (is_function(value))
    return as_str(as_function(value)->source);
  if (is_object(value))
    return ascii("#<Object>");
  return to_string(value);
}

static RT_COLD tsv property_error(const tsstr *const *parts, size_t count) {
  tsstr *labels[16];
  uint64_t total = 0;
  for (size_t i = 0; i < count; i++) {
    labels[i] = symbol_key(parts[i])
                    ? symbol_description_string((tsstr *)parts[i])
                    : (tsstr *)parts[i];
    total += labels[i]->len;
  }
  if (total > TSLLVM_MAX_STRING_LENGTH)
    return range_error("Invalid string length");
  tsstr *message = str_alloc((uint32_t)total);
  uint32_t offset = 0;
  for (size_t i = 0; i < count; i++) {
    memcpy(message->units + offset, labels[i]->units,
           labels[i]->len * sizeof *message->units);
    offset += labels[i]->len;
  }
  return throw_boxed_error(TYPE_ERROR, from_str(message));
}

#define PROPERTY_ERROR(...)                                                    \
  property_error((const tsstr *[]){__VA_ARGS__},                               \
                 sizeof((const tsstr *[]){__VA_ARGS__}) / sizeof(tsstr *))

#include "tsllvm_descriptors.c"

tsv tsllvm_rt_object_get(tsv receiver, tsv key, uint64_t *cache) {
  if (is_plain_object(receiver) && is_typed_array(as_object(receiver)) &&
      is_num(key)) {
    tsview *view = (tsview *)as_object(receiver);
    double index = to_d(key) + 0.0; // ToPropertyKey turns numeric -0 into "0".
    return binary_valid_index(view, index)
               ? typed_array_read(view, (uint64_t)index)
               : TSV_UNDEFINED;
  }
  if (nullish(receiver)) {
    tsstr *property =
        is_object(key) ? ascii("#<Object>") : diagnostic_value(key);
    return property_type_error(receiver, property, "Cannot read properties of ",
                               " (reading '");
  }
  key = tsllvm_rt_property_key(key);
  if (key == TSV_EXCEPTION)
    return key;
  tsstr *property = as_str(key);
  if (is_str(receiver)) {
    tsstr *s = as_str(receiver);
    if (str_eq(property, key_length()))
      return from_d(s->len);
    uint32_t i = array_index(property);
    if (i < s->len)
      return from_str(str_copy_units(s->units + i, 1));
  }
  if (!is_object(receiver))
    return get_property(receiver, property);
  return get_object_property(receiver, property, receiver, cache);
}

// Node snapshots only own CommonJS properties. A throwing getter supplies
// undefined without aborting module evaluation.
tsv tsllvm_rt_object_own_export(tsv exports, tsv key) {
  if (nullish(exports)) {
    type_error("Cannot convert undefined or null to object");
    return TSV_EXCEPTION;
  }
  if (!is_object(exports)) {
    tsstr *name = as_str(key);
    if (!is_str(exports) || (!str_eq(name, key_length()) &&
                             array_index(name) >= as_str(exports)->len))
      return TSV_UNDEFINED;
    uint64_t cache = 0;
    return tsllvm_rt_object_get(exports, key, &cache);
  }
  tsv own = own_descriptor(exports, as_str(key), NULL, NULL);
  if (own == TSV_EXCEPTION)
    return own;
  if (own == TSV_FALSE)
    return TSV_UNDEFINED;
  tsv value = get_property(exports, as_str(key));
  if (value != TSV_EXCEPTION)
    return value;
  tsllvm_rt_take_exception();
  return TSV_UNDEFINED;
}

static tsv set_property(tsv base, tsv receiver, tsstr *property, tsv data,
                        bool strict) {
  if (is_plain_object(base) && is_typed_array(as_object(base))) {
    double index;
    tsview *view = (tsview *)as_object(base);
    if (binary_numeric_key(property, &index)) {
      if (base == receiver)
        return typed_array_write(view, index, data) ? TSV_TRUE : TSV_EXCEPTION;
      if (!binary_valid_index(view, index))
        return TSV_TRUE;
    }
  }
  uint64_t i;
  tsv exotic = TSV_UNDEFINED;
  tsobject *holder =
      lookup_property(is_object(base) ? base : primitive_prototype(base),
                      property, &i, &exotic);
  if (RT_LINKED(TSLLVM_LINK_PROXY) && exotic != TSV_UNDEFINED)
    return PROXY_DISPATCH(exotic, SET, .key = property, .receiver = receiver,
                          .data = data, .strict = strict);
  if (!holder && i == INTEGER_INDEX_BARRIER)
    return TSV_TRUE;
  uint8_t flags = holder ? slot_flags(holder, i) : DATA_PROPERTY;
  if (is_str(base) && (str_eq(property, key_length()) ||
                       array_index(property) < as_str(base)->len))
    flags = 0;
  if ((is_object(base) && as_object(base)->properties.module_namespace) ||
      (is_object(receiver) &&
       as_object(receiver)->properties.module_namespace)) {
    if (!strict)
      return TSV_FALSE;
    if (!holder)
      return PROPERTY_ERROR(ascii("Cannot add property "), property,
                            ascii(", object is not extensible"));
    return PROPERTY_ERROR(ascii("Cannot assign to read only property '"),
                          property, ascii("' of object '[object Module]'"));
  }
  if (flags & ACCESSOR) {
    tsv setter = ((tsaccessor *)(uintptr_t)holder->properties.slots[i])->set;
    if (setter != TSV_UNDEFINED) {
      tsv result = call_js(setter, receiver, &data, 1);
      return result == TSV_EXCEPTION ? result : TSV_TRUE;
    }
  } else if (is_object(receiver) && (flags & WRITABLE)) {
    if (proxy_kind(as_object(receiver)->header.kind))
      return set_exotic_receiver(receiver, property, data, strict);
    if (is_typed_array(as_object(receiver))) {
      double index;
      tsview *view = (tsview *)as_object(receiver);
      if (binary_numeric_key(property, &index)) {
        if (binary_valid_index(view, index))
          return typed_array_write(view, index, data) ? TSV_TRUE
                                                      : TSV_EXCEPTION;
        if (strict)
          return PROPERTY_ERROR(ascii("Cannot redefine property: "), property);
        return TSV_FALSE;
      }
    }
    if (is_function(receiver))
      init_function(receiver);
    tsobject *obj = as_object(receiver);
    uint64_t existing = holder == obj ? i : own_slot(obj, property);
    uint8_t own_flags =
        existing == MISSING_SLOT ? DATA_PROPERTY : slot_flags(obj, existing);
    if (own_flags & ACCESSOR) {
      if (strict)
        return PROPERTY_ERROR(ascii("Cannot redefine property: "), property);
      return TSV_FALSE;
    }
    if (own_flags & WRITABLE) {
      requested_descriptor desc = {.present = HAS_VALUE, .value = data};
      if (existing == MISSING_SLOT) {
        desc.present |= DATA_PROPERTY;
        desc.flags = DATA_PROPERTY;
      }
      define_result result =
          define_own_at(receiver, obj, property, existing, desc);
      if (result == DEFINE_ABRUPT)
        return TSV_EXCEPTION;
      if (result == DEFINE_OK)
        return TSV_TRUE;
      if (!strict)
        return TSV_FALSE;
      if (result == DEFINE_BLOCKED_LENGTH)
        return blocked_array_length(((tsarray *)obj)->length);
      if (result == DEFINE_NOT_EXTENSIBLE)
        return PROPERTY_ERROR(ascii("Cannot add property "), property,
                              ascii(", object is not extensible"));
      if (result == DEFINE_READONLY_LENGTH || existing == LENGTH_SLOT) {
        return PROPERTY_ERROR(
            ascii("Cannot assign to read only property 'length' of "
                  "object '[object Array]'"));
      }
      return define_error(property, result);
    }
    flags = own_flags;
  }

  if (strict) {
    if (flags & ACCESSOR)
      return PROPERTY_ERROR(ascii("Cannot set property "), property,
                            ascii(" of "), diagnostic_value(receiver),
                            ascii(" which has only a getter"));
    const char *type = is_function(receiver) ? "function"
                       : is_str(receiver)    ? "string"
                       : is_num(receiver)    ? "number"
                       : is_bigint(receiver) ? "bigint"
                       : is_object(receiver) ? NULL
                                             : "boolean";
    if (!(flags & WRITABLE) && !type)
      return PROPERTY_ERROR(ascii("Cannot assign to read only property '"),
                            property, ascii("' of object '"),
                            diagnostic_value(receiver), ascii("'"));
    if (!(flags & WRITABLE))
      return PROPERTY_ERROR(ascii("Cannot assign to read only property '"),
                            property, ascii("' of "), ascii(type), ascii(" '"),
                            diagnostic_value(receiver), ascii("'"));
    return PROPERTY_ERROR(ascii("Cannot create property '"), property,
                          ascii("' on "), ascii(type), ascii(" '"),
                          diagnostic_value(receiver), ascii("'"));
  }
  return TSV_FALSE;
}

static tsv assign_property(tsv base, tsv receiver, tsv key, tsv data,
                           bool strict) {
  if (nullish(base)) {
    tsstr *property = is_object(key) ? NULL : diagnostic_value(key);
    return property_type_error(base, property, "Cannot set properties of ",
                               " (setting '");
  }
  key = tsllvm_rt_property_key(key);
  if (key == TSV_EXCEPTION)
    return key;
  tsv result = set_property(base, receiver, as_str(key), data, strict);
  return result == TSV_EXCEPTION ? result : data;
}

tsv tsllvm_rt_object_set(tsv receiver, tsv key, tsv data, uint64_t strict) {
  if (is_plain_object(receiver) && is_typed_array(as_object(receiver)) &&
      is_num(key))
    return typed_array_write((tsview *)as_object(receiver), to_d(key) + 0.0,
                             data)
               ? data
               : TSV_EXCEPTION;
  return assign_property(receiver, receiver, key, data, strict);
}

#include "tsllvm_dense_access.c"
#include "tsllvm_literal_access.c"

static tsv delete_property_impl(tsv receiver, tsstr *property, bool strict) {
  bool fixed =
      is_str(receiver) && (str_eq(property, key_length()) ||
                           array_index(property) < as_str(receiver)->len);
  if (is_object(receiver)) {
    tsobject *obj = as_object(receiver);
    if (proxy_kind(obj->header.kind))
      return PROXY_DISPATCH(receiver, DELETE, .key = property,
                            .strict = strict);
    if (is_function(receiver))
      init_function(receiver);
    uint64_t i = own_slot(obj, property);
    if (i != MISSING_SLOT) {
      fixed = (i & TYPED_ELEMENT_SLOT) != 0;
      fixed |= !(slot_flags(obj, i) & CONFIGURABLE);
      if (!fixed && (i & ELEMENT_SLOT))
        element_delete((tsarray *)obj, (uint32_t)i);
      else if (!fixed) {
        use_dictionary(obj);
        tsproperties *p = &obj->properties;
        uint32_t tail = --p->count - i;
        memmove(p->dictionary + i, p->dictionary + i + 1,
                tail * sizeof *p->dictionary);
        memmove(p->slots + i, p->slots + i + 1, tail * sizeof *p->slots);
        index_dictionary(p);
        invalidate_property(obj, property);
      }
    }
  }
  return from_bool(!fixed);
}

#ifndef TSLLVM_CONSOLE_COMPILER
static tsv delete_property(tsv receiver, tsstr *property) {
  return delete_property_impl(receiver, property, false);
}
#endif

tsv tsllvm_rt_object_delete(tsv receiver, tsv key, uint64_t strict) {
  if (nullish(receiver)) {
    type_error("Cannot convert undefined or null to object");
    return TSV_EXCEPTION;
  }
  key = tsllvm_rt_property_key(key);
  if (key == TSV_EXCEPTION)
    return key;
  tsstr *property = as_str(key);
  tsv result = delete_property_impl(receiver, property, strict);
  if (result == TSV_FALSE && strict) {
    if (is_plain_object(receiver) && is_typed_array(as_object(receiver))) {
      const char *name = typed_array_name((tsview *)as_object(receiver));
      return PROPERTY_ERROR(ascii("Cannot delete property '"), property,
                            ascii("' of [object "), ascii(name), ascii("]"));
    }
    tsstr *label = is_str(receiver)     ? ascii("[object String]")
                   : is_array(receiver) ? ascii("[object Array]")
                                        : diagnostic_value(receiver);
    return PROPERTY_ERROR(ascii("Cannot delete property '"), property,
                          ascii("' of "), label);
  }
  return result;
}

tsv tsllvm_rt_object_has(tsv key, tsv receiver) {
  if (!is_object(receiver)) {
    return PROPERTY_ERROR(ascii("Cannot use 'in' operator to search for '"),
                          diagnostic_value(key), ascii("' in "),
                          diagnostic_value(receiver));
  }
  key = tsllvm_rt_property_key(key);
  if (key == TSV_EXCEPTION)
    return key;
  return has_property(receiver, as_str(key));
}

tsv tsllvm_rt_instanceof(tsv value, tsv constructor);

static tsv ordinary_has_instance(tsv value, tsv constructor) {
  if (!is_function(constructor))
    return TSV_FALSE;
  tsv target = bound_target(constructor);
  if (target != TSV_UNDEFINED)
    return tsllvm_rt_instanceof(value, target);
  if (!is_object(value))
    return TSV_FALSE;
  tsv prototype = get_property(constructor, key_prototype());
  if (prototype == TSV_EXCEPTION)
    return prototype;
  if (!is_object(prototype)) {
    return PROPERTY_ERROR(ascii("Function has non-object prototype '"),
                          diagnostic_value(prototype),
                          ascii("' in instanceof check"));
  }
  tsv p = get_prototype(value);
  for (; is_object(p); p = get_prototype(p))
    if (p == prototype)
      return TSV_TRUE;
  return p == TSV_EXCEPTION ? p : TSV_FALSE;
}

tsv tsllvm_rt_instanceof(tsv value, tsv constructor) {
  if (!is_object(constructor)) {
    type_error("Right-hand side of 'instanceof' is not an object");
    return TSV_EXCEPTION;
  }
  tsv method = get_property(constructor, well_known_hasInstance());
  if (method == TSV_EXCEPTION)
    return method;
  if (method != TSV_UNDEFINED && method != TSV_NULL) {
    if (!is_function(method)) {
      type_error("symbol is not a function");
      return TSV_EXCEPTION;
    }
    tsv result = call_js(method, constructor, &value, 1);
    return result == TSV_EXCEPTION ? result : from_bool(truthy(result));
  }
  if (!is_function(constructor)) {
    type_error(is_object(constructor)
                   ? "Right-hand side of 'instanceof' is not callable"
                   : "Right-hand side of 'instanceof' is not an object");
    return TSV_EXCEPTION;
  }
  return ordinary_has_instance(value, constructor);
}

// External linkage also lets the precompiled runtime resolve this cold call
// when the small dispatch body is imported into the program's LLVM module.
RT_COLD tsv tsllvm_rt_invoke_not_callable(const uint8_t *label,
                                          int64_t length) {
  return PROPERTY_ERROR(str_from_wtf8(label, (size_t)length),
                        ascii(" is not a function"));
}

RT_INLINE tsv invoke_checked(tsv callee, tsv receiver, const tsv *args,
                             uint64_t count, const uint8_t *label,
                             int64_t length) {
  if (!is_function(callee))
    return tsllvm_rt_invoke_not_callable(label, length);
  return call_js(callee, receiver, args, count);
}

__attribute__((noinline)) tsv tsllvm_rt_invoke(tsv callee, tsv receiver,
                                               const tsv *args, uint64_t count,
                                               const uint8_t *label,
                                               int64_t length) {
  return invoke_checked(callee, receiver, args, count, label, length);
}

extern inline __attribute__((always_inline)) tsv
tsllvm_rt_invoke_inline(tsv callee, tsv receiver, const tsv *args,
                        uint64_t count, const uint8_t *label, int64_t length) {
  return invoke_checked(callee, receiver, args, count, label, length);
}

extern inline __attribute__((always_inline)) tsv tsllvm_rt_invoke_known(
    tsv callee, tsv receiver, const tsv *args, uint64_t count, tscode entry) {
  return enter_callable_at(callee, receiver, args, count, TSV_UNDEFINED, entry);
}

typedef struct {
  tsstr *key;
  uint32_t index;
  uint64_t slot;
} tsorderedkey;

static int key_order(const void *left, const void *right) {
  const tsorderedkey *a = left, *b = right;
  if (symbol_key(a->key) != symbol_key(b->key))
    return symbol_key(a->key) ? 1 : -1;
  if (a->index != b->index)
    return a->index < b->index ? -1 : 1;
  // The virtual length property predates all named properties.
  uint64_t left_slot = a->slot == LENGTH_SLOT ? 0 : a->slot + 1;
  uint64_t right_slot = b->slot == LENGTH_SLOT ? 0 : b->slot + 1;
  return (left_slot > right_slot) - (left_slot < right_slot);
}

static tsorderedkey *ordered_keys_limited(tsobject *obj, bool enumerable_only,
                                          uint32_t *count,
                                          uint64_t element_limit) {
  tsproperties *p = &obj->properties;
  const tsproperty *fields = fields_of(obj);
  *count = 0;
  tsarray *array = obj->header.kind == TSV_HEAP_ARRAY ? (tsarray *)obj : NULL;
  uint64_t elements = array                 ? array->extent
                      : is_typed_array(obj) ? typed_array_length((tsview *)obj)
                                            : 0;
  if (elements > element_limit)
    elements = element_limit;
  size_t capacity = p->count + elements + (array && !enumerable_only);
  if (!capacity)
    return NULL;
  tsorderedkey *keys = xrealloc(NULL, capacity * sizeof *keys);
  if (array) {
    // A hole can account for a display entry, but it never consumes a key.
    for (uint32_t i = 0; i < array->extent && *count < elements; i++)
      if (dense_has(array, i))
        keys[(*count)++] = (tsorderedkey){num_to_str(i), i, ELEMENT_SLOT | i};
    if (!enumerable_only)
      keys[(*count)++] = (tsorderedkey){key_length(), UINT32_MAX, LENGTH_SLOT};
  } else {
    for (uint32_t i = 0; i < elements; i++)
      keys[(*count)++] =
          (tsorderedkey){num_to_str(i), i, TYPED_ELEMENT_SLOT | i};
  }
  // Virtual elements arrive in index order, followed by the array's length.
  // Stored indexes (such as sparse elements) must sort before length.
  uint32_t sort_from = *count;
  bool ns = p->module_namespace;
  for (uint32_t i = ns ? 1 : 0; i < p->count; i++) {
    if (!enumerable_only || (fields[i].flags & ENUMERABLE)) {
      tsstr *key = fields[i].key;
      uint32_t index = array_index(key);
      if (index != UINT32_MAX)
        sort_from = 0;
      keys[(*count)++] = (tsorderedkey){key, index, i};
    }
  }
  // Namespace export names are already in UTF-16 order, even if numeric.
  if (ns && !enumerable_only)
    keys[(*count)++] = (tsorderedkey){fields[0].key, UINT32_MAX, 0};
  if (!ns && *count - sort_from > 1)
    qsort(keys + sort_from, *count - sort_from, sizeof *keys, key_order);
  return keys;
}

typedef struct {
  tsorderedkey *keys;
  uint32_t count;
} tskeylist;

static bool own_property_keys(tsv value, tskeylist *list) {
  if (proxy_kind(as_object(value)->header.kind))
    return PROXY_DISPATCH(value, KEYS, .out = list) != TSV_EXCEPTION;
  tsobject *obj = object_storage(value);
  list->keys = ordered_keys_limited(obj, false, &list->count,
                                    UINT32_MAX - obj->properties.count);
  return true;
}

static bool enumerable_string_keys(tsv value, tskeylist *list) {
  bool exotic = proxy_kind(as_object(value)->header.kind);
  if (exotic) {
    if (!own_property_keys(value, list))
      return false;
  } else {
    tsobject *obj = object_storage(value);
    list->keys = ordered_keys_limited(obj, true, &list->count,
                                      UINT32_MAX - obj->properties.count);
  }
  uint32_t used = 0;
  for (uint32_t i = 0; i < list->count; ++i) {
    tsstr *key = list->keys[i].key;
    if (symbol_key(key))
      continue;
    if (exotic) {
      unsigned flags;
      tsv found = own_descriptor(value, key, &flags, NULL);
      if (found == TSV_EXCEPTION) {
        free(list->keys);
        return false;
      }
      if (found == TSV_FALSE || !(flags & ENUMERABLE))
        continue;
    }
    list->keys[used++] = list->keys[i];
  }
  list->count = used;
  return true;
}

#include "../core/tsllvm_binding.c"

typedef struct {
  tsv receiver;
  tsstr **keys;
  uint32_t pos, count;
  bool failed;
} tsforin;

typedef struct {
  tsstr *key;
  bool candidate;
} tsforinkey;

tsforin *tsllvm_rt_for_in(tsv receiver) {
  tsforin *iterator = heap_alloc_layout(sizeof *iterator, HEAP_FOR_IN);
  *iterator = (tsforin){.receiver = receiver};
  tsforinkey *seen = NULL;
  uint32_t count = 0, capacity = 0;
  tsv value = receiver;
  for (; is_object(value); value = get_prototype(value)) {
    tskeylist own;
    if (!own_property_keys(value, &own)) {
      value = TSV_EXCEPTION;
      break;
    }
    tsobject *obj = as_object(value);
    bool exotic = proxy_kind(obj->header.kind);
    // OwnPropertyKeys already guarantees unique keys for this object.
    // Only keys on nearer objects in the chain can shadow them.
    uint32_t nearer_count = count;
    for (uint32_t i = 0; i < own.count; ++i) {
      tsstr *key = own.keys[i].key;
      if (symbol_key(key))
        continue;
      uint32_t j = 0;
      while (j < nearer_count && !str_eq(seen[j].key, key))
        ++j;
      if (j != nearer_count)
        continue;
      if (count == capacity) {
        capacity = capacity ? capacity * 2 : 8;
        seen = xrealloc(seen, capacity * sizeof *seen);
      }
      // V8 collects proxy keys before evaluating their enumerability. An
      // ordinary non-enumerable key can shadow an inherited candidate.
      bool candidate =
          exotic || (slot_flags(obj, own.keys[i].slot) & ENUMERABLE);
      seen[count++] = (tsforinkey){key, candidate};
      iterator->count += candidate;
    }
    free(own.keys);
  }
  iterator->failed = value == TSV_EXCEPTION;
  if (!iterator->failed && iterator->count) {
    iterator->keys =
        heap_alloc_layout(iterator->count * sizeof *iterator->keys, HEAP_LEAF);
    for (uint32_t i = 0, out = 0; i < count; ++i)
      if (seen[i].candidate)
        iterator->keys[out++] = seen[i].key;
  }
  free(seen);
  return iterator;
}

tsv tsllvm_rt_for_in_next(tsforin *iterator) {
  if (iterator->failed)
    return TSV_EXCEPTION;
  if (is_str(iterator->receiver)) {
    if (iterator->pos >= as_str(iterator->receiver)->len)
      return TSV_UNDEFINED;
    return from_str(num_to_str(iterator->pos++));
  }
  // Mutations may remove a key, or reveal an inherited one with that name.
  while (iterator->pos < iterator->count) {
    tsstr *key = iterator->keys[iterator->pos++];
    tsv value = iterator->receiver;
    for (; is_object(value); value = get_prototype(value)) {
      unsigned flags;
      requested_descriptor desc;
      tsv found = own_descriptor(
          value, key, &flags,
          as_object(value)->properties.module_namespace ? &desc : NULL);
      if (found == TSV_EXCEPTION)
        return found;
      if (found == TSV_TRUE) {
        if (flags & ENUMERABLE)
          return from_str(key);
        break;
      }
    }
    if (value == TSV_EXCEPTION)
      return value;
  }
  return TSV_UNDEFINED;
}

static tsv array_call(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target);
