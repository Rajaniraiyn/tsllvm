// Included by the intrinsic registry after the shared object and iterator APIs.
#include "tsllvm_ordered_hash.c"

#include "../heap/tsllvm_weak_kept.c"

typedef enum {
  COLLECTION_MAP,
  COLLECTION_SET,
  COLLECTION_WEAK_MAP,
  COLLECTION_WEAK_SET,
  COLLECTION_WEAK_REF,
  COLLECTION_FINALIZATION_REGISTRY,
} tscollection_kind;

typedef struct tsfinalization_cell {
  struct tsfinalization_cell *next;
  tsv target, holdings, token;
} tsfinalization_cell;

typedef struct {
  tsobject object;
  tscollection_kind kind;
  union {
    tsordered_table table;
    tsv target;
    struct {
      tsv cleanup;
      tsfinalization_cell *cells;
      tsfinalization_cell *cleared;
      bool scheduled;
      bool active;
    } registry;
  } data;
} tscollection;

typedef enum {
  COLLECTION_KEYS,
  COLLECTION_VALUES,
  COLLECTION_ENTRIES
} tscollection_iteration;

typedef struct {
  tsobject object;
  tscollection *source;
  tscollection_cursor cursor;
  tscollection_kind brand;
  tscollection_iteration mode;
} tscollection_iterator;

STATIC_STR(collection_add_key, "add")
STATIC_STR(collection_set_key, "set")
STATIC_STR(collection_has_key, "has")
STATIC_STR(collection_keys_key, "keys")
STATIC_STR(collection_size_key, "size")

static const char *const collection_names[] = {
    "Map", "Set", "WeakMap", "WeakSet", "WeakRef", "FinalizationRegistry"};

static tsv collection_prototype(tscollection_kind kind) {
  switch (kind) {
  case COLLECTION_MAP:
    return builtin_MapPrototype;
  case COLLECTION_SET:
    return builtin_SetPrototype;
  case COLLECTION_WEAK_MAP:
    return builtin_WeakMapPrototype;
  case COLLECTION_WEAK_SET:
    return builtin_WeakSetPrototype;
  case COLLECTION_WEAK_REF:
    return builtin_WeakRefPrototype;
  case COLLECTION_FINALIZATION_REGISTRY:
    return builtin_FinalizationRegistryPrototype;
  }
  abort();
}

static tscollection *as_collection(tsv value) {
  return RT_LINKED(TSLLVM_LINK_COLLECTIONS) && is_plain_object(value) &&
                 as_object(value)->header.kind == TSV_HEAP_COLLECTION
             ? (tscollection *)as_object(value)
             : NULL;
}

static tsv collection_object_value(tsobject *object) {
  tsv value = (uintptr_t)object;
#if !TSV_USE_JSC
  value |= TSV_NANBOX_OBJECT;
#endif
  return value;
}

static bool small_collection_linear_search(void) {
  static int enabled;
  if (!enabled)
    enabled = getenv("TSLLVM_DISABLE_SMALL_COLLECTION_LINEAR") ? -1 : 1;
  return enabled > 0;
}

static tsv collection_new(tscollection_kind kind, tsv prototype) {
  tscollection *object = heap_alloc_layout(sizeof *object, HEAP_COLLECTION);
  *object = (tscollection){.object = {.header = {0, 0, TSV_HEAP_COLLECTION},
                                      .properties = {.prototype = prototype}},
                           .kind = kind};
  if (kind <= COLLECTION_WEAK_SET)
    object->data.table.order.previous = &object->data.table.order;
  if (kind <= COLLECTION_SET)
    object->data.table.allow_linear = small_collection_linear_search();
  return collection_object_value(&object->object);
}

static tsstr *collection_diagnostic(tsv value) {
  const tscollection *collection = as_collection(value);
  if (collection)
    return str_concat(
        str_concat(ascii("#<"), ascii(collection_names[collection->kind])),
        ascii(">"));
  if (is_array(value))
    return ascii("[object Array]");
  if (is_regexp(value))
    return ascii("[object RegExp]");
  if (is_plain_object(value)) {
    const tsobject *object = as_object(value);
    if (object->properties.prototype == TSV_NULL)
      return ascii("[object Object]");
    if (object->has_wrapped) {
      if (is_num(object->wrapped))
        return ascii("[object Number]");
      if (is_str(object->wrapped))
        return ascii("[object String]");
      if (is_symbol(object->wrapped))
        return ascii("[object Symbol]");
      return ascii("[object Boolean]");
    }
  }
  return diagnostic_value(value);
}

static tsv collection_receiver_error(const char *owner, const char *method,
                                     tsv receiver) {
  const char *getter = strncmp(method, "get ", 4) == 0 ? "get " : "";
  if (*getter)
    method += 4;
  tsstr *label = collection_diagnostic(receiver);
  return PROPERTY_ERROR(ascii("Method "), ascii(getter), ascii(owner),
                        ascii(".prototype."), ascii(method),
                        ascii(" called on incompatible receiver "), label);
}

static bool can_be_held_weakly(tsv value) {
  return is_object(value) ||
         (is_symbol(value) && !symbol_is_registered(as_str(value)));
}

static bool collection_is_map(tscollection_kind kind) {
  return kind == COLLECTION_MAP || kind == COLLECTION_WEAK_MAP;
}

static bool read_iterable_entry(tsv item, tsv entry[2]) {
  if (!is_object(item)) {
    PROPERTY_ERROR(ascii("Iterator value "), collection_diagnostic(item),
                   ascii(" is not an entry object"));
    return false;
  }
  entry[0] = indexed_get(item, 0, false);
  if (entry[0] == TSV_EXCEPTION)
    return false;
  entry[1] = indexed_get(item, 1, false);
  return entry[1] != TSV_EXCEPTION;
}

static tsv collection_constructor(tscollection_kind kind, tsv self,
                                  const tsv *args, uint64_t n, tsv new_target) {
  if (new_target == TSV_UNDEFINED)
    return PROPERTY_ERROR(ascii("Constructor "), ascii(collection_names[kind]),
                          ascii(" requires 'new'"));
  tsv argument = tsllvm_rt_arg(args, n, 0);
  if (kind == COLLECTION_WEAK_REF && !can_be_held_weakly(argument)) {
    type_error("WeakRef: invalid target");
    return TSV_EXCEPTION;
  }
  if (kind == COLLECTION_FINALIZATION_REGISTRY && !is_function(argument)) {
    type_error("FinalizationRegistry: cleanup must be callable");
    return TSV_EXCEPTION;
  }
  tsv prototype = collection_prototype(kind);
  if (self != new_target) {
    tsv candidate = get_property(new_target, key_prototype());
    if (candidate == TSV_EXCEPTION)
      return candidate;
    if (is_object(candidate)) {
      prototype = candidate;
    } else {
      tsrealm *realm = get_function_realm(new_target);
      if (!realm)
        return TSV_EXCEPTION;
      tsrealm *saved = enter_realm(realm);
      init_intrinsics();
      prototype = collection_prototype(kind);
      leave_realm(saved);
    }
  }
  tsv result = collection_new(kind, prototype);
  tscollection *object = as_collection(result);
  if (kind == COLLECTION_WEAK_REF) {
    object->data.target = argument;
    weak_keep_during_job(argument);
    return result;
  }
  if (kind == COLLECTION_FINALIZATION_REGISTRY) {
    object->data.registry.cleanup = argument;
    return result;
  }
  if (nullish(argument))
    return result;

  bool map = collection_is_map(kind);
  tsv adder =
      get_property(result, map ? collection_set_key() : collection_add_key());
  if (adder == TSV_EXCEPTION)
    return adder;
  if (!is_function(adder))
    return PROPERTY_ERROR(
        ascii("'"), collection_diagnostic(adder),
        ascii(map ? "' returned for property 'set' of object '#<"
                  : "' returned for property 'add' of object '#<"),
        ascii(collection_names[kind]), ascii(">' is not a function"));
  tsiterator_record record;
  if (!iterator_open(&record, argument, ":", 1))
    return TSV_EXCEPTION;
  tsv item;
  while (iterator_next_value(&record, &item)) {
    tsv inputs[] = {item, TSV_UNDEFINED};
    if (map && !read_iterable_entry(item, inputs))
      return iterator_close_throw(&record);
    if (enter_callable(adder, result, inputs, map ? 2 : 1, TSV_UNDEFINED) ==
        TSV_EXCEPTION)
      return iterator_close_throw(&record);
  }
  return item == TSV_EXCEPTION ? item : result;
}

#define COLLECTION_CONSTRUCTOR(name, kind)                                     \
  static tsv name(tsv self, tsv receiver, const tsv *args, uint64_t n,         \
                  NATIVE_NEW_TARGET) {                                         \
    (void)receiver;                                                            \
    return collection_constructor(kind, self, args, n, new_target);            \
  }
COLLECTION_CONSTRUCTOR(map_constructor, COLLECTION_MAP)
COLLECTION_CONSTRUCTOR(set_constructor, COLLECTION_SET)
COLLECTION_CONSTRUCTOR(weak_map_constructor, COLLECTION_WEAK_MAP)
COLLECTION_CONSTRUCTOR(weak_set_constructor, COLLECTION_WEAK_SET)
COLLECTION_CONSTRUCTOR(weak_ref_constructor, COLLECTION_WEAK_REF)
COLLECTION_CONSTRUCTOR(finalization_registry_constructor,
                       COLLECTION_FINALIZATION_REGISTRY)
#undef COLLECTION_CONSTRUCTOR

static tsv collection_iterator_prototype(tscollection_kind kind) {
  return kind == COLLECTION_MAP ? builtin_MapIteratorPrototype
                                : builtin_SetIteratorPrototype;
}

static tsv collection_make_iterator(tscollection *source,
                                    tscollection_iteration mode,
                                    tscollection_entry *anchor) {
  tscollection_iterator *iterator =
      heap_alloc_layout(sizeof *iterator, HEAP_COLLECTION_ITERATOR);
  *iterator = (tscollection_iterator){
      .object = {.header = {0, 0, TSV_HEAP_COLLECTION_ITERATOR},
                 .properties = {.prototype = collection_iterator_prototype(
                                    source->kind)}},
      .source = source,
      .brand = source->kind,
      .mode = mode};
  collection_cursor_attach(&iterator->cursor,
                           anchor ? anchor : &source->data.table.order);
  return collection_object_value(&iterator->object);
}

static tsv collection_iteration_value(tscollection *source,
                                      const tscollection_entry *entry,
                                      tscollection_iteration mode) {
  tsv key = collection_entry_key(&source->data.table, entry);
  tsv value = source->kind == COLLECTION_MAP ? entry->value : key;
  if (mode == COLLECTION_ENTRIES) {
    tsv pair = tsllvm_rt_array_new();
    tsllvm_rt_array_append(pair, key);
    tsllvm_rt_array_append(pair, value);
    return pair;
  }
  return mode == COLLECTION_KEYS ? key : value;
}

static tsv collection_iterator_next(tsv receiver, tscollection_kind kind) {
  tscollection_iterator *iterator =
      (tscollection_iterator *)as_object(receiver);
  if (!is_plain_object(receiver) ||
      iterator->object.header.kind != TSV_HEAP_COLLECTION_ITERATOR ||
      iterator->brand != kind)
    return collection_receiver_error(kind == COLLECTION_MAP ? "Map Iterator"
                                                            : "Set Iterator",
                                     "next", receiver);
  if (!iterator->source)
    return iterator_result(TSV_UNDEFINED, true);
  tscollection_entry *entry = collection_cursor_step(&iterator->cursor);
  if (!entry) {
    iterator->source = NULL;
    return iterator_result(TSV_UNDEFINED, true);
  }
  return iterator_result(
      collection_iteration_value(iterator->source, entry, iterator->mode),
      false);
}

#define COLLECTION_NEXT(name, kind)                                            \
  static tsv name(tsv self, tsv receiver, const tsv *args, uint64_t n,         \
                  NATIVE_NEW_TARGET) {                                         \
    (void)self;                                                                \
    (void)args;                                                                \
    (void)n;                                                                   \
    return collection_iterator_next(receiver, kind);                           \
  }
COLLECTION_NEXT(map_iterator_next, COLLECTION_MAP)
COLLECTION_NEXT(set_iterator_next, COLLECTION_SET)
#undef COLLECTION_NEXT

static tsv collection_for_each(tscollection *source, tsv receiver, tsv callback,
                               tsv this_arg) {
  if (!is_function(callback)) {
    if (is_symbol(callback))
      type_error("symbol is not a function");
    else
      array_callback_error(callback);
    return TSV_EXCEPTION;
  }
  tsordered_table *table = &source->data.table;
  tscollection_cursor cursor;
  collection_cursor_attach(&cursor, &table->order);
  tscollection_entry *entry;
  while ((entry = collection_cursor_step(&cursor))) {
    tsv key = collection_entry_key(table, entry);
    tsv inputs[] = {source->kind == COLLECTION_MAP ? entry->value : key, key,
                    receiver};
    if (enter_callable(callback, this_arg, inputs, 3, TSV_UNDEFINED) ==
        TSV_EXCEPTION) {
      collection_cursor_detach(&cursor);
      return TSV_EXCEPTION;
    }
  }
  return TSV_UNDEFINED;
}

typedef enum {
  OP_GET,
  OP_SET,
  OP_ADD,
  OP_HAS,
  OP_DELETE,
  OP_CLEAR,
  OP_SIZE,
  OP_KEYS,
  OP_VALUES,
  OP_ENTRIES,
  OP_FOR_EACH,
  OP_GET_OR_INSERT,
  OP_GET_OR_INSERT_COMPUTED,
} tscollection_op;

static tsv collection_method(tsv receiver, tscollection_kind kind,
                             const char *method, tscollection_op op,
                             const tsv *args, uint64_t n) {
  tscollection *object = as_collection(receiver);
  if (!object || object->kind != kind)
    return collection_receiver_error(collection_names[kind], method, receiver);
  tsordered_table *table = &object->data.table;
  tsv key = tsllvm_rt_arg(args, n, 0);
  tsv value = tsllvm_rt_arg(args, n, 1);
  switch (op) {
  case OP_GET: {
    tscollection_entry *entry = collection_find(table, key);
    return entry ? entry->value : TSV_UNDEFINED;
  }
  case OP_SET:
  case OP_ADD:
    if (kind == COLLECTION_WEAK_MAP && !can_be_held_weakly(key)) {
      type_error("Invalid value used as weak map key");
      return TSV_EXCEPTION;
    }
    if (kind == COLLECTION_WEAK_SET && !can_be_held_weakly(key)) {
      type_error("Invalid value used in weak set");
      return TSV_EXCEPTION;
    }
    collection_put(table, key, op == OP_SET ? value : TSV_UNDEFINED);
    return receiver;
  case OP_HAS:
    return from_bool(collection_find(table, key) != NULL);
  case OP_DELETE:
    return from_bool(collection_delete(table, key));
  case OP_CLEAR:
    collection_clear(table);
    return TSV_UNDEFINED;
  case OP_SIZE:
    return from_d((double)table->count);
  case OP_KEYS:
    return collection_make_iterator(object, COLLECTION_KEYS, NULL);
  case OP_VALUES:
    return collection_make_iterator(object, COLLECTION_VALUES, NULL);
  case OP_ENTRIES:
    return collection_make_iterator(object, COLLECTION_ENTRIES, NULL);
  case OP_FOR_EACH:
    return collection_for_each(object, receiver, key, value);
  case OP_GET_OR_INSERT:
  case OP_GET_OR_INSERT_COMPUTED: {
    if (op == OP_GET_OR_INSERT_COMPUTED && !is_function(value))
      return PROPERTY_ERROR(
          ascii(collection_names[kind]),
          ascii(".prototype.getOrInsertComputed is not a function"));
    if (kind == COLLECTION_WEAK_MAP && !can_be_held_weakly(key)) {
      type_error("Invalid value used as weak map key");
      return TSV_EXCEPTION;
    }
    tscollection_entry *entry = collection_find(table, key);
    if (entry)
      return entry->value;
    if (op == OP_GET_OR_INSERT_COMPUTED) {
      if (is_num(key) && to_d(key) == 0)
        key = from_d(0);
      value = enter_callable(value, TSV_UNDEFINED, &key, 1, TSV_UNDEFINED);
      if (value == TSV_EXCEPTION)
        return value;
    }
    collection_put(table, key, value);
    return value;
  }
  }
  abort();
}

#define COLLECTION_METHOD(handler, kind, name, op)                             \
  static tsv handler(tsv self, tsv receiver, const tsv *args, uint64_t n,      \
                     NATIVE_NEW_TARGET) {                                      \
    (void)self;                                                                \
    return collection_method(receiver, kind, name, op, args, n);               \
  }
COLLECTION_METHOD(map_get, COLLECTION_MAP, "get", OP_GET)
COLLECTION_METHOD(map_set, COLLECTION_MAP, "set", OP_SET)
COLLECTION_METHOD(map_has, COLLECTION_MAP, "has", OP_HAS)
COLLECTION_METHOD(map_delete, COLLECTION_MAP, "delete", OP_DELETE)
COLLECTION_METHOD(map_clear, COLLECTION_MAP, "clear", OP_CLEAR)
COLLECTION_METHOD(map_size, COLLECTION_MAP, "get size", OP_SIZE)
COLLECTION_METHOD(map_keys, COLLECTION_MAP, "keys", OP_KEYS)
COLLECTION_METHOD(map_values, COLLECTION_MAP, "values", OP_VALUES)
COLLECTION_METHOD(map_entries, COLLECTION_MAP, "entries", OP_ENTRIES)
COLLECTION_METHOD(map_for_each, COLLECTION_MAP, "forEach", OP_FOR_EACH)
COLLECTION_METHOD(map_get_or_insert, COLLECTION_MAP, "getOrInsert",
                  OP_GET_OR_INSERT)
COLLECTION_METHOD(map_get_or_insert_computed, COLLECTION_MAP,
                  "getOrInsertComputed", OP_GET_OR_INSERT_COMPUTED)
COLLECTION_METHOD(set_has, COLLECTION_SET, "has", OP_HAS)
COLLECTION_METHOD(set_add, COLLECTION_SET, "add", OP_ADD)
COLLECTION_METHOD(set_delete, COLLECTION_SET, "delete", OP_DELETE)
COLLECTION_METHOD(set_clear, COLLECTION_SET, "clear", OP_CLEAR)
COLLECTION_METHOD(set_size, COLLECTION_SET, "get size", OP_SIZE)
COLLECTION_METHOD(set_values, COLLECTION_SET, "values", OP_VALUES)
COLLECTION_METHOD(set_entries, COLLECTION_SET, "entries", OP_ENTRIES)
COLLECTION_METHOD(set_for_each, COLLECTION_SET, "forEach", OP_FOR_EACH)
COLLECTION_METHOD(weak_map_get, COLLECTION_WEAK_MAP, "get", OP_GET)
COLLECTION_METHOD(weak_map_set, COLLECTION_WEAK_MAP, "set", OP_SET)
COLLECTION_METHOD(weak_map_has, COLLECTION_WEAK_MAP, "has", OP_HAS)
COLLECTION_METHOD(weak_map_delete, COLLECTION_WEAK_MAP, "delete", OP_DELETE)
COLLECTION_METHOD(weak_map_get_or_insert, COLLECTION_WEAK_MAP, "getOrInsert",
                  OP_GET_OR_INSERT)
COLLECTION_METHOD(weak_map_get_or_insert_computed, COLLECTION_WEAK_MAP,
                  "getOrInsertComputed", OP_GET_OR_INSERT_COMPUTED)
COLLECTION_METHOD(weak_set_has, COLLECTION_WEAK_SET, "has", OP_HAS)
COLLECTION_METHOD(weak_set_add, COLLECTION_WEAK_SET, "add", OP_ADD)
COLLECTION_METHOD(weak_set_delete, COLLECTION_WEAK_SET, "delete", OP_DELETE)
#undef COLLECTION_METHOD

static bool open_collection_iterator(tsiterator_record *record, tsv source,
                                     tsv method) {
  tscollection *object = as_collection(source);
  if (!object)
    return false;
  tscode code = as_function(method)->code;
  tscollection_iteration mode;
  if (object->kind == COLLECTION_MAP && map_iterator_next_cell.valid) {
    if (code == map_entries)
      mode = COLLECTION_ENTRIES;
    else if (code == map_keys)
      mode = COLLECTION_KEYS;
    else if (code == map_values)
      mode = COLLECTION_VALUES;
    else
      return false;
  } else if (object->kind == COLLECTION_SET && set_iterator_next_cell.valid) {
    if (code == set_values)
      mode = COLLECTION_VALUES;
    else if (code == set_entries)
      mode = COLLECTION_ENTRIES;
    else
      return false;
  } else {
    return false;
  }

  // The caller may copy the unopened record into its final storage.
  // Attach its intrusive cursor only once the first step runs.
  *record = (tsiterator_record){.collection = source, .collection_mode = mode};
  return true;
}

static tscollection_entry *
advance_collection_iterator(tsiterator_record *record) {
  tscollection *source = as_collection(record->collection);
  tscollection_cursor *cursor = &record->cursor;
  if (!cursor->anchor)
    collection_cursor_attach(cursor, &source->data.table.order);
  tscollection_entry *entry = collection_cursor_step(cursor);
  record->done = !entry;
  return entry;
}

static tsv step_collection_iterator(tsiterator_record *record,
                                    bool read_value) {
  tscollection_entry *entry = advance_collection_iterator(record);
  return entry && read_value
             ? collection_iteration_value(as_collection(record->collection),
                                          entry, record->collection_mode)
             : TSV_UNDEFINED;
}

static tsv
materialize_collection_iterator_for_close(tsiterator_record *record) {
  tscollection *source = as_collection(record->collection);
  tscollection_entry *anchor = record->cursor.anchor;
  if (anchor)
    collection_cursor_detach(&record->cursor);
  const tswatchpoint *absence = source->kind == COLLECTION_MAP
                                    ? &map_iterator_absent_return
                                    : &set_iterator_absent_return;
  if (absence->valid ||
      !may_have_property(collection_iterator_prototype(source->kind),
                         key_return()))
    return TSV_UNDEFINED;
  return collection_make_iterator(source, record->collection_mode, anchor);
}

typedef struct {
  tsv receiver, has, keys;
  double size;
} tsset_record;

static bool get_set_record(tsset_record *record, tsv other,
                           const char *method) {
  if (!is_object(other)) {
    PROPERTY_ERROR(ascii("Set.prototype."), ascii(method),
                   ascii(" argument must be an object"));
    return false;
  }
  tsv size = tsllvm_rt_unary_plus(get_property(other, collection_size_key()));
  if (size == TSV_EXCEPTION)
    return false;
  double number = to_d(size);
  if (isnan(number)) {
    type_error("The .size property is NaN");
    return false;
  }
  number = trunc(number);
  if (number < 0) {
    const char prefix[] = "'";
    char text[64];
    int length = num_format(number, text);
    const char suffix[] = "' is an invalid size";
    char message[sizeof prefix + sizeof text + sizeof suffix];
    message[0] = prefix[0];
    memcpy(message + 1, text, length);
    memcpy(message + 1 + length, suffix, sizeof suffix);
    throw_error_wtf8(RANGE_ERROR, message, 1 + length + sizeof suffix - 1);
    return false;
  }
  tsv has = get_property(other, collection_has_key());
  if (has == TSV_EXCEPTION)
    return false;
  if (!is_function(has)) {
    type_error("string \"has\" is not a function");
    return false;
  }
  tsv keys = get_property(other, collection_keys_key());
  if (keys == TSV_EXCEPTION)
    return false;
  if (!is_function(keys)) {
    type_error("string \"keys\" is not a function");
    return false;
  }
  *record = (tsset_record){other, has, keys, number};
  return true;
}

typedef enum {
  SET_UNION,
  SET_INTERSECTION,
  SET_DIFFERENCE,
  SET_SYMMETRIC_DIFFERENCE,
  SET_IS_SUBSET,
  SET_IS_SUPERSET,
  SET_IS_DISJOINT,
} tsset_operation;

static tsv set_with_has(tsset_operation op, tsordered_table *source,
                        tsordered_table *result, const tsset_record *other) {
  // Difference visits the snapshot. Intersection and the predicates visit
  // the receiver's live data, which the has callback can mutate.
  tsordered_table *visited = op == SET_DIFFERENCE ? result : source;
  tscollection_cursor cursor;
  collection_cursor_attach(&cursor, &visited->order);
  tscollection_entry *entry;
  while ((entry = collection_cursor_step(&cursor))) {
    tsv key = collection_entry_key(visited, entry);
    tsv found =
        enter_callable(other->has, other->receiver, &key, 1, TSV_UNDEFINED);
    if (found == TSV_EXCEPTION || (op == SET_IS_SUBSET && !truthy(found)) ||
        (op == SET_IS_DISJOINT && truthy(found))) {
      collection_cursor_detach(&cursor);
      return found == TSV_EXCEPTION ? found : TSV_FALSE;
    }
    if (truthy(found)) {
      if (op == SET_DIFFERENCE)
        collection_delete(result, key);
      else if (op == SET_INTERSECTION)
        collection_put(result, key, TSV_UNDEFINED);
    }
  }
  return TSV_TRUE;
}

static bool set_keys_open(tsiterator_record *record,
                          const tsset_record *other) {
  return open_collection_iterator(record, other->receiver, other->keys) ||
         iterator_from_named_method(
             record, other->receiver, other->keys,
             "Result of the keys method is not an object");
}

static tsv set_with_keys(tsset_operation op, tsordered_table *source,
                         tsordered_table *result, tsiterator_record *record) {
  if (!record->collection && !is_function(record->next)) {
    type_error("string \"next\" is not a function");
    return TSV_EXCEPTION;
  }
  tsv key;
  while (iterator_next_value(record, &key)) {
    switch (op) {
    case SET_UNION:
      collection_put(result, key, TSV_UNDEFINED);
      break;
    case SET_DIFFERENCE:
      collection_delete(result, key);
      break;
    case SET_INTERSECTION:
      if (collection_find(source, key))
        collection_put(result, key, TSV_UNDEFINED);
      break;
    case SET_SYMMETRIC_DIFFERENCE:
      if (collection_find(source, key))
        collection_delete(result, key);
      else
        collection_put(result, key, TSV_UNDEFINED);
      break;
    case SET_IS_SUPERSET:
    case SET_IS_DISJOINT:
      if ((collection_find(source, key) != NULL) == (op == SET_IS_DISJOINT))
        return iterator_close(record) == TSV_EXCEPTION ? TSV_EXCEPTION
                                                       : TSV_FALSE;
      break;
    case SET_IS_SUBSET:
      abort();
    }
  }
  return key == TSV_EXCEPTION ? key : TSV_TRUE;
}

static tsv set_operation(tsv receiver, tsv operand, const char *name,
                         tsset_operation op) {
  tscollection *object = as_collection(receiver);
  if (!object || object->kind != COLLECTION_SET)
    return collection_receiver_error("Set", name, receiver);
  tsset_record other;
  if (!get_set_record(&other, operand, name))
    return TSV_EXCEPTION;

  tsordered_table *source = &object->data.table;
  double size = (double)source->count;
  if ((op == SET_IS_SUBSET && size > other.size) ||
      (op == SET_IS_SUPERSET && size < other.size))
    return TSV_FALSE;

  bool use_has =
      op == SET_IS_SUBSET || ((op == SET_INTERSECTION || op == SET_DIFFERENCE ||
                               op == SET_IS_DISJOINT) &&
                              size <= other.size);
  bool predicate =
      op == SET_IS_SUBSET || op == SET_IS_SUPERSET || op == SET_IS_DISJOINT;
  tsv result = predicate ? TSV_UNDEFINED
                         : collection_new(COLLECTION_SET, builtin_SetPrototype);
  tsordered_table *output =
      predicate ? NULL : &as_collection(result)->data.table;

  tsiterator_record keys;
  bool open = use_has || op == SET_DIFFERENCE || set_keys_open(&keys, &other);
  if (!open)
    return TSV_EXCEPTION;
  if (output && op != SET_INTERSECTION)
    for (tscollection_entry *entry = source->order.next; entry;
         entry = entry->next)
      collection_put(output, collection_entry_key(source, entry),
                     TSV_UNDEFINED);
  if (!use_has && op == SET_DIFFERENCE && !set_keys_open(&keys, &other)) {
    collection_clear(output);
    return TSV_EXCEPTION;
  }

  tsv completion = use_has ? set_with_has(op, source, output, &other)
                           : set_with_keys(op, source, output, &keys);
  if (predicate)
    return completion;
  if (completion == TSV_EXCEPTION) {
    collection_clear(output);
    return completion;
  }
  return result;
}

#define SET_OPERATION(handler, method, operation)                              \
  static tsv handler(tsv self, tsv receiver, const tsv *args, uint64_t n,      \
                     NATIVE_NEW_TARGET) {                                      \
    (void)self;                                                                \
    return set_operation(receiver, tsllvm_rt_arg(args, n, 0), method,          \
                         operation);                                           \
  }
SET_OPERATION(set_union, "union", SET_UNION)
SET_OPERATION(set_intersection, "intersection", SET_INTERSECTION)
SET_OPERATION(set_difference, "difference", SET_DIFFERENCE)
SET_OPERATION(set_symmetric_difference, "symmetricDifference",
              SET_SYMMETRIC_DIFFERENCE)
SET_OPERATION(set_is_subset_of, "isSubsetOf", SET_IS_SUBSET)
SET_OPERATION(set_is_superset_of, "isSupersetOf", SET_IS_SUPERSET)
SET_OPERATION(set_is_disjoint_from, "isDisjointFrom", SET_IS_DISJOINT)
#undef SET_OPERATION

static tsv group_by(bool map, const tsv *args, uint64_t n) {
  tsv items = tsllvm_rt_arg(args, n, 0);
  if (nullish(items)) {
    type_error(map ? "Map.groupBy called on null or undefined"
                   : "Object.groupBy called on null or undefined");
    return TSV_EXCEPTION;
  }
  tsv callback = tsllvm_rt_arg(args, n, 1);
  if (!is_function(callback))
    return PROPERTY_ERROR(collection_diagnostic(callback),
                          ascii(" is not a function"));
  tsiterator_record record;
  if (!iterator_open(&record, items, ":", 1))
    return TSV_EXCEPTION;
  tsv result = map ? collection_new(COLLECTION_MAP, builtin_MapPrototype)
                   : object_new(TSV_NULL, TSV_HEAP_OBJECT);
  for (uint64_t index = 0;; index++) {
    if (index == MAX_SAFE_LENGTH) {
      type_error("Too many elements in groupBy");
      return iterator_close_throw(&record);
    }
    tsv item = iterator_step(&record, true);
    if (item == TSV_EXCEPTION)
      return item;
    if (record.done)
      return result;

    tsv inputs[] = {item, from_d((double)index)};
    tsv key = enter_callable(callback, TSV_UNDEFINED, inputs, 2, TSV_UNDEFINED);
    if (!map && key != TSV_EXCEPTION)
      key = tsllvm_rt_property_key(key);
    if (key == TSV_EXCEPTION)
      return iterator_close_throw(&record);

    tsv group;
    if (map) {
      tsordered_table *table = &as_collection(result)->data.table;
      tscollection_entry *entry = collection_find(table, key);
      group = entry ? entry->value : tsllvm_rt_array_new();
      if (!entry)
        collection_put(table, key, group);
    } else {
      tsobject *object = as_object(result);
      tsstr *name = as_str(key);
      uint64_t slot = own_slot(object, name);
      group = slot != MISSING_SLOT ? get_own(object, slot, result)
                                   : tsllvm_rt_array_new();
      if (slot == MISSING_SLOT)
        define(object, name, group, DATA_PROPERTY);
    }
    if (tsllvm_rt_array_append(group, item) == TSV_EXCEPTION)
      return iterator_close_throw(&record);
  }
}

static tsv map_group_by(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return group_by(true, args, n);
}

static tsv object_group_by(tsv self, tsv receiver, const tsv *args, uint64_t n,
                           NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return group_by(false, args, n);
}

static tsv object_from_entries(tsv self, tsv receiver, const tsv *args,
                               uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv iterable = tsllvm_rt_arg(args, n, 0);
  if (nullish(iterable)) {
    type_error("undefined is not iterable");
    return TSV_EXCEPTION;
  }
  tsv result = tsllvm_rt_object_new();
  tsiterator_record record;
  if (!iterator_open(&record, iterable, ":", 1))
    return TSV_EXCEPTION;

  tsv item;
  while (iterator_next_value(&record, &item)) {
    tsv entry[2];
    if (!read_iterable_entry(item, entry))
      return iterator_close_throw(&record);
    tsv key = tsllvm_rt_property_key(entry[0]);
    if (key == TSV_EXCEPTION)
      return iterator_close_throw(&record);
    define(as_object(result), as_str(key), entry[1], DATA_PROPERTY);
  }
  return item == TSV_EXCEPTION ? item : result;
}

static tsv collection_species(tsv self, tsv receiver, const tsv *args,
                              uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)n;
  return receiver;
}

static tsv weak_ref_deref(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)n;
  tscollection *object = as_collection(receiver);
  if (!object || object->kind != COLLECTION_WEAK_REF)
    return collection_receiver_error("WeakRef", "deref", receiver);
  weak_keep_during_job(object->data.target);
  return object->data.target;
}

static tsv invalid_unregister_token(tsv token) {
  return PROPERTY_ERROR(ascii("Invalid unregisterToken ('"),
                        diagnostic_value(token), ascii("')"));
}

static tsv finalization_register(tsv self, tsv receiver, const tsv *args,
                                 uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  tscollection *object = as_collection(receiver);
  if (!object || object->kind != COLLECTION_FINALIZATION_REGISTRY)
    return collection_receiver_error("FinalizationRegistry", "register",
                                     receiver);
  tsv target = tsllvm_rt_arg(args, n, 0);
  tsv holdings = tsllvm_rt_arg(args, n, 1);
  tsv token = tsllvm_rt_arg(args, n, 2);
  if (!can_be_held_weakly(target)) {
    type_error("FinalizationRegistry.prototype.register: invalid target");
    return TSV_EXCEPTION;
  }
  if (target == holdings) {
    type_error("FinalizationRegistry.prototype.register: target and holdings "
               "must not be same");
    return TSV_EXCEPTION;
  }
  if (token != TSV_UNDEFINED && !can_be_held_weakly(token))
    return invalid_unregister_token(token);
  tsfinalization_cell *cell = xrealloc(NULL, sizeof *cell);
  heap_charge_allocation(sizeof *cell);
  *cell = (tsfinalization_cell){object->data.registry.cells, target, holdings,
                                token};
  object->data.registry.cells = cell;
  return TSV_UNDEFINED;
}

static bool finalization_remove(tsfinalization_cell **link, tsv token) {
  bool removed = false;
  while (*link) {
    tsfinalization_cell *cell = *link;
    if (cell->token == token) {
      *link = cell->next;
      free(cell);
      removed = true;
    } else {
      link = &cell->next;
    }
  }
  return removed;
}

static tsv finalization_unregister(tsv self, tsv receiver, const tsv *args,
                                   uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  tscollection *object = as_collection(receiver);
  if (!object || object->kind != COLLECTION_FINALIZATION_REGISTRY)
    return collection_receiver_error("FinalizationRegistry", "unregister",
                                     receiver);
  tsv token = tsllvm_rt_arg(args, n, 0);
  if (!can_be_held_weakly(token))
    return invalid_unregister_token(token);
  bool removed = finalization_remove(&object->data.registry.cells, token);
  removed |= finalization_remove(&object->data.registry.cleared, token);
  return from_bool(removed);
}

static void init_collection_prototypes(void) {
  builtin_MapPrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_SetPrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_WeakMapPrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_WeakSetPrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_WeakRefPrototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_FinalizationRegistryPrototype =
      object_new(object_prototype, TSV_HEAP_OBJECT);
  builtin_MapIteratorPrototype =
      object_new(builtin_IteratorPrototype, TSV_HEAP_OBJECT);
  builtin_SetIteratorPrototype =
      object_new(builtin_IteratorPrototype, TSV_HEAP_OBJECT);
}

static void watch_collection_iterators(void) {
  watch_property(as_object(builtin_MapIteratorPrototype), key_next(),
                 &map_iterator_next_cell);
  watch_property(as_object(builtin_SetIteratorPrototype), key_next(),
                 &set_iterator_next_cell);
  watch_absent_property(builtin_MapIteratorPrototype, key_return(),
                        &map_iterator_absent_return);
  watch_absent_property(builtin_SetIteratorPrototype, key_return(),
                        &set_iterator_absent_return);
}
