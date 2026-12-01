// Included after the array helpers, before their intrinsic registration.
typedef enum {
  ITER_ARRAY_KEY,
  ITER_ARRAY_VALUE,
  ITER_ARRAY_ENTRY,
  ITER_STRING,
} tsiteration;

typedef struct {
  tsobject object;
  tsv source;
  uint64_t index;
  tsiteration kind;
} tsnative_iterator;

typedef struct tscollection_cursor tscollection_cursor;
typedef struct tscollection_entry tscollection_entry;

struct tscollection_cursor {
  tscollection_entry *anchor;
  tscollection_cursor *next;
  tscollection_cursor **link;
};

typedef struct {
  tsv iterator;
  tsv next;
  tsv array; // Private array iterator, materialized only if close observes it.
  uint64_t index;
  tsv collection;
  tscollection_cursor cursor;
  bool done;
  uint8_t collection_mode;
} tsiterator_record;

static bool open_collection_iterator(tsiterator_record *record, tsv source,
                                     tsv method);
static tsv step_collection_iterator(tsiterator_record *record, bool read_value);
static tsv materialize_collection_iterator_for_close(tsiterator_record *record);

tsv tsllvm_rt_array_new(void);
tsv tsllvm_rt_array_append(tsv array, tsv value);

static tsstr *well_known_iterator(void);
static void init_iterator_intrinsics(void);

STATIC_STR(key_next, "next")
STATIC_STR(key_done, "done")
STATIC_STR(key_value, "value")
STATIC_STR(key_return, "return")

static tsv iterator_result(tsv value, bool done) {
  tsv result = object_new(object_prototype, TSV_HEAP_OBJECT);
  define(as_object(result), key_value(), value, DATA_PROPERTY);
  define(as_object(result), key_done(), from_bool(done), DATA_PROPERTY);
  return result;
}

static tsv native_iterator(tsv source, uint64_t index, tsiteration kind) {
  tsnative_iterator *iterator =
      heap_alloc_layout(sizeof *iterator, HEAP_NATIVE_ITERATOR);
  *iterator = (tsnative_iterator){
      .object = {.header = {0, 0, TSV_HEAP_NATIVE_ITERATOR},
                 .properties = {.prototype = kind == ITER_STRING
                                                 ? string_iterator_prototype
                                                 : array_iterator_prototype}},
      .source = source,
      .index = index,
      .kind = kind};
  tsv result = (uintptr_t)iterator;
#if !TSV_USE_JSC
  result |= TSV_NANBOX_OBJECT;
#endif
  return result;
}

static tsv iterator_identity(tsv self __attribute__((unused)),
                             tsv receiver __attribute__((unused)),
                             const tsv *args __attribute__((unused)),
                             uint64_t count __attribute__((unused)),
                             tsv new_target __attribute__((unused))) {
  return receiver;
}

static tsv array_iterator_create(tsv receiver, tsiteration kind) {
  init_iterator_intrinsics();
  tsv source = is_object(receiver) ? receiver : box_primitive(receiver);
  return source == TSV_EXCEPTION ? source : native_iterator(source, 0, kind);
}

static tsv array_keys(tsv self __attribute__((unused)), tsv receiver,
                      const tsv *args __attribute__((unused)),
                      uint64_t count __attribute__((unused)),
                      tsv new_target __attribute__((unused))) {
  return array_iterator_create(receiver, ITER_ARRAY_KEY);
}

static tsv array_values(tsv self __attribute__((unused)), tsv receiver,
                        const tsv *args __attribute__((unused)),
                        uint64_t count __attribute__((unused)),
                        tsv new_target __attribute__((unused))) {
  return array_iterator_create(receiver, ITER_ARRAY_VALUE);
}

static tsv array_entries(tsv self __attribute__((unused)), tsv receiver,
                         const tsv *args __attribute__((unused)),
                         uint64_t count __attribute__((unused)),
                         tsv new_target __attribute__((unused))) {
  return array_iterator_create(receiver, ITER_ARRAY_ENTRY);
}

static tsv array_next(tsv self __attribute__((unused)), tsv receiver,
                      const tsv *args __attribute__((unused)),
                      uint64_t count __attribute__((unused)),
                      tsv new_target __attribute__((unused))) {
  if (!is_plain_object(receiver) ||
      as_object(receiver)->header.kind != TSV_HEAP_NATIVE_ITERATOR ||
      ((tsnative_iterator *)as_object(receiver))->kind == ITER_STRING) {
    return PROPERTY_ERROR(ascii("Method Array Iterator.prototype.next called "
                                "on incompatible receiver "),
                          is_array(receiver) ? ascii("[object Array]")
                                             : diagnostic_value(receiver));
  }
  tsnative_iterator *iterator = (tsnative_iterator *)as_object(receiver);
  tsv source = iterator->source;
  if (source == TSV_UNDEFINED)
    return iterator_result(TSV_UNDEFINED, true);
  uint64_t length;
  bool typed = is_plain_object(source) && is_typed_array(as_object(source));
  if (typed ? !typed_array_iterator_length(source, &length)
            : !array_length_of(source, &length, "Array Iterator"))
    return TSV_EXCEPTION;
  uint64_t index = iterator->index;
  if (index >= length) {
    iterator->source = TSV_UNDEFINED;
    return iterator_result(TSV_UNDEFINED, true);
  }
  iterator->index++;
  if (iterator->kind == ITER_ARRAY_KEY)
    return iterator_result(from_d((double)index), false);
  tsv value = typed ? typed_array_read((tsview *)as_object(source), index)
                    : indexed_get(source, index, false);
  if (value == TSV_EXCEPTION)
    return value;
  if (iterator->kind == ITER_ARRAY_ENTRY) {
    tsv entry = fresh_array(0);
    tsllvm_rt_array_append(entry, from_d((double)index));
    tsllvm_rt_array_append(entry, value);
    value = entry;
  }
  return iterator_result(value, false);
}

static tsv string_iterator(tsv self __attribute__((unused)), tsv receiver,
                           const tsv *args __attribute__((unused)),
                           uint64_t count __attribute__((unused)),
                           tsv new_target __attribute__((unused))) {
  if (nullish(receiver)) {
    type_error("String.prototype[Symbol.iterator] called on null or undefined");
    return TSV_EXCEPTION;
  }
  init_iterator_intrinsics();
  tsstr *source = to_string(receiver);
  return source ? native_iterator(from_str(source), 0, ITER_STRING)
                : TSV_EXCEPTION;
}

static tsv string_next(tsv self __attribute__((unused)), tsv receiver,
                       const tsv *args __attribute__((unused)),
                       uint64_t count __attribute__((unused)),
                       tsv new_target __attribute__((unused))) {
  if (!is_plain_object(receiver) ||
      as_object(receiver)->header.kind != TSV_HEAP_NATIVE_ITERATOR ||
      ((tsnative_iterator *)as_object(receiver))->kind != ITER_STRING) {
    return PROPERTY_ERROR(ascii("Method String Iterator.prototype.next called "
                                "on incompatible receiver "),
                          is_array(receiver) ? ascii("[object Array]")
                                             : diagnostic_value(receiver));
  }
  tsnative_iterator *iterator = (tsnative_iterator *)as_object(receiver);
  if (iterator->source == TSV_UNDEFINED)
    return iterator_result(TSV_UNDEFINED, true);
  tsstr *source = as_str(iterator->source);
  uint32_t index = iterator->index;
  if (index == source->len) {
    iterator->source = TSV_UNDEFINED;
    return iterator_result(TSV_UNDEFINED, true);
  }
  tsv value = string_iterator_next(source, &index);
  iterator->index = index;
  return iterator_result(value, false);
}

static bool iterator_direct(tsiterator_record *record, tsv iterator) {
  tsv next = get_property(iterator, key_next());
  if (next == TSV_EXCEPTION)
    return false;
  *record = (tsiterator_record){.iterator = iterator, .next = next};
  return true;
}

static bool iterator_from_named_method(tsiterator_record *record, tsv source,
                                       tsv method, const char *bad_result) {
  tsv iterator = call_js(method, source, NULL, 0);
  if (iterator == TSV_EXCEPTION)
    return false;
  if (!is_object(iterator)) {
    type_error(bad_result);
    return false;
  }
  return iterator_direct(record, iterator);
}

static tsv iterator_call(tsv method, tsv receiver, const tsv *args,
                         uint64_t count) {
  if (!is_function(method)) {
    array_callback_error(method);
    return TSV_EXCEPTION;
  }
  return call_js(method, receiver, args, count);
}

static bool iterator_from_method(tsiterator_record *record, tsv source,
                                 tsv method) {
  return iterator_from_named_method(
      record, source, method,
      "Result of the Symbol.iterator method is not an object");
}

static void iterator_bad_value(tsv value) {
  tsstr *kind =
      value == TSV_NULL        ? ascii("object null")
      : value == TSV_UNDEFINED ? ascii("undefined")
      : is_object(value)       ? ascii("object")
      : is_num(value)    ? str_concat(ascii("number "), diagnostic_value(value))
      : is_bigint(value) ? ascii("bigint")
      : is_symbol(value) ? ascii("symbol")
      : is_str(value) ? ascii("string")
                      : str_concat(ascii("boolean "), diagnostic_value(value));
  PROPERTY_ERROR(
      kind,
      ascii(" is not iterable (cannot read property Symbol(Symbol.iterator))"));
}

static bool iterator_open(tsiterator_record *record, tsv source,
                          const char *message, int64_t length) {
  init_iterator_intrinsics();
  bool delegate = length == 6 && memcmp(message, "@yield", 6) == 0;
  if (!delegate && is_array(source) && array_iterable.valid &&
      array_iterator_next.valid &&
      as_object(source)->properties.prototype == array_prototype &&
      own_slot(as_object(source), well_known_iterator()) == MISSING_SLOT) {
    tsarray *array = (tsarray *)as_object(source);
    if (!array->sparse && !array->present && array->extent == array->length) {
      *record = (tsiterator_record){.array = source};
      return true;
    }
  }
  tsv method = get_property(source, well_known_iterator());
  if (method == TSV_EXCEPTION)
    return false;
  if (!is_function(method)) {
    if (length >= 6 && memcmp(message, "@call ", 6) == 0) {
      if (nullish(source))
        PROPERTY_ERROR(str_from_wtf8((const uint8_t *)message + 6, length - 6),
                       ascii(" is not iterable (cannot read property "),
                       diagnostic_value(source), ascii(")"));
      else
        type_error("Spread syntax requires ...iterable[Symbol.iterator] to be "
                   "a function");
    } else if (delegate || (length == 1 && message[0] == ':')) {
      iterator_bad_value(source);
    } else {
      throw_error_wtf8(TYPE_ERROR, message, length);
    }
    return false;
  }
  return (!delegate && open_collection_iterator(record, source, method)) ||
         iterator_from_method(record, source, method);
}

static tsv iterator_require_result(tsv result) {
  if (result != TSV_EXCEPTION && !is_object(result))
    return PROPERTY_ERROR(ascii("Iterator result "), diagnostic_value(result),
                          ascii(" is not an object"));
  return result;
}

static tsv iterator_step(tsiterator_record *record, bool read_value) {
  if (record->done)
    return TSV_UNDEFINED;
  if (record->collection)
    return step_collection_iterator(record, read_value);
  if (record->array) {
    tsarray *array = (tsarray *)as_object(record->array);
    if (record->index >= array->length) {
      record->done = true;
      return TSV_UNDEFINED;
    }
    uint64_t index = record->index++;
    tsv value =
        read_value ? indexed_get(record->array, index, false) : TSV_UNDEFINED;
    if (value == TSV_EXCEPTION)
      record->done = true;
    return value;
  }
  tsv result = iterator_require_result(
      iterator_call(record->next, record->iterator, NULL, 0));
  tsv done =
      result == TSV_EXCEPTION ? result : get_property(result, key_done());
  if (done == TSV_EXCEPTION || truthy(done)) {
    record->done = true;
    return done == TSV_EXCEPTION ? done : TSV_UNDEFINED;
  }
  tsv value = read_value ? get_property(result, key_value()) : TSV_UNDEFINED;
  if (value == TSV_EXCEPTION)
    record->done = true;
  return value;
}

// A false result leaves either exhaustion or TSV_EXCEPTION in the value.
RT_INLINE bool iterator_next_value(tsiterator_record *record, tsv *value) {
  *value = iterator_step(record, true);
  return *value != TSV_EXCEPTION && !record->done;
}

static tsv iterator_close(tsiterator_record *record) {
  if (record->done)
    return TSV_UNDEFINED;
  record->done = true;
  if (record->collection) {
    record->iterator = materialize_collection_iterator_for_close(record);
    if (record->iterator == TSV_UNDEFINED)
      return TSV_UNDEFINED;
  } else if (record->array) {
    if (array_iterator_absent_return.valid ||
        !may_have_property(array_iterator_prototype, key_return()))
      return TSV_UNDEFINED;
    record->iterator =
        native_iterator(record->array, record->index, ITER_ARRAY_VALUE);
  }
  tsv method = get_property(record->iterator, key_return());
  if (method == TSV_EXCEPTION || nullish(method))
    return method;
  tsv result =
      iterator_require_result(iterator_call(method, record->iterator, NULL, 0));
  return result == TSV_EXCEPTION ? result : TSV_UNDEFINED;
}

static void iterator_close_ignoring_error(tsiterator_record *record) {
  if (iterator_close(record) == TSV_EXCEPTION)
    tsllvm_rt_take_exception();
}

// A throw from the iterator's return method cannot replace the incoming throw.
static RT_COLD tsv iterator_close_throw(tsiterator_record *record) {
  tspending_exception exception = take_pending_exception();
#ifndef TSLLVM_CONSOLE_COMPILER
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, &exception.value, 1, HEAP_ROOT_BOXED);
#endif
  iterator_close(record);
#ifndef TSLLVM_CONSOLE_COMPILER
  tsllvm_rt_heap_pop_roots(&roots);
#endif
  restore_pending_exception(exception);
  return TSV_EXCEPTION;
}

_Static_assert(sizeof(tsiterator_record) ==
                   TSLLVM_ITERATOR_RECORD_WORDS * sizeof(uint64_t),
               "iterator record size does not match the compiler ABI");

tsiterator_record *tsllvm_rt_iterator_open(tsv source, const char *message,
                                           int64_t length,
                                           tsiterator_record *storage) {
  tsiterator_record record;
  if (!iterator_open(&record, source, message, length))
    return NULL;
  if (!storage)
    storage = heap_alloc_layout(sizeof *storage, HEAP_ITERATOR_RECORD);
  *storage = record;
  return storage;
}

tsv tsllvm_rt_iterator_step(tsiterator_record *record, uint64_t read_value) {
  return iterator_step(record, read_value);
}

tsv tsllvm_rt_iterator_done(tsiterator_record *record) {
  return from_bool(record->done);
}

tsv tsllvm_rt_iterator_close(tsiterator_record *record) {
  return iterator_close(record);
}

tsv tsllvm_rt_iterator_close_abrupt(tsiterator_record *record) {
  iterator_close_ignoring_error(record);
  return TSV_UNDEFINED;
}

static tsv iterator_append_values(tsiterator_record *record, tsv target,
                                  bool close_on_append_error) {
  tsv value;
  while (iterator_next_value(record, &value)) {
    if (tsllvm_rt_array_append(target, value) == TSV_EXCEPTION)
      return close_on_append_error ? iterator_close_throw(record)
                                   : TSV_EXCEPTION;
  }
  return value == TSV_EXCEPTION ? value : target;
}

tsv tsllvm_rt_iterator_collect(tsiterator_record *record) {
  return iterator_append_values(record, tsllvm_rt_array_new(), true);
}

static void init_iterator_intrinsics(void) {
  if (array_iterator_prototype)
    return;
  init_intrinsics();
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define NATIVE_ITERATOR_PROTOTYPE(holder, tag, entry)                          \
  holder = object_new(builtin_IteratorPrototype, TSV_HEAP_OBJECT);             \
  define(as_object(holder), key_next(), native(entry, "next", 0),              \
         WRITABLE | CONFIGURABLE);                                             \
  define(as_object(holder), well_known_toStringTag(), from_str(ascii(tag)),    \
         CONFIGURABLE);
#include "tsllvm_intrinsics.def"
#undef NATIVE_ITERATOR_PROTOTYPE
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
  watch_property(as_object(array_iterator_prototype), key_next(),
                 &array_iterator_next);
  watch_absent_property(array_iterator_prototype, key_return(),
                        &array_iterator_absent_return);
}

tsv tsllvm_rt_array_spread(tsv target, tsv source, const char *message,
                           int64_t message_length) {
  tsiterator_record record;
  if (!iterator_open(&record, source, message, message_length))
    return TSV_EXCEPTION;
  return iterator_append_values(&record, target, true);
}

static tsv array_from(tsv self __attribute__((unused)), tsv receiver,
                      const tsv *args __attribute__((unused)), uint64_t n,
                      tsv new_target __attribute__((unused))) {
  tsv source = array_argument(args, n, 0);
  tsv mapper = array_argument(args, n, 1);
  tsv this_arg = array_argument(args, n, 2);
  if (mapper != TSV_UNDEFINED && !is_function(mapper)) {
    array_callback_error(mapper);
    return TSV_EXCEPTION;
  }
  if (nullish(source)) {
    type_error("Cannot convert undefined or null to object");
    return TSV_EXCEPTION;
  }
  tsv method = get_property(source, well_known_iterator());
  if (method == TSV_EXCEPTION)
    return method;
  bool iterable = !nullish(method);
  if (iterable && !is_function(method)) {
    type_error("Found non-callable @@iterator");
    return TSV_EXCEPTION;
  }
  uint64_t length = 0;
  if (!iterable) {
    if (!is_object(source))
      source = box_primitive(source);
    if (source == TSV_EXCEPTION ||
        !array_length_of(source, &length, "Array.from"))
      return TSV_EXCEPTION;
  }
  tsv result = array_form_result(receiver, length, iterable);
  if (result == TSV_EXCEPTION)
    return result;
  tsiterator_record record;
  if (iterable && !open_collection_iterator(&record, source, method) &&
      !iterator_from_method(&record, source, method))
    return TSV_EXCEPTION;
  uint64_t index = 0;
  for (; iterable || index < length; index++) {
    if (index == MAX_SAFE_LENGTH) {
      type_error("Array.from iterator exceeded the maximum safe integer");
      return iterator_close_throw(&record);
    }
    tsv value = iterable ? iterator_step(&record, true)
                         : indexed_get(source, index, false);
    if (value == TSV_EXCEPTION)
      return value;
    if (iterable && record.done)
      break;
    if (mapper != TSV_UNDEFINED) {
      tsv inputs[] = {value, from_d((double)index)};
      value = enter_callable(mapper, this_arg, inputs, 2, TSV_UNDEFINED);
    }
    if (value == TSV_EXCEPTION || !create_element(result, index, value))
      return iterable ? iterator_close_throw(&record) : TSV_EXCEPTION;
  }
  return put_length(result, index) ? result : TSV_EXCEPTION;
}

static tsv *spread_arguments(tsv list) {
  tsarray *array = (tsarray *)as_object(list);
  tsv *args =
      array->length ? xrealloc(NULL, array->length * sizeof *args) : NULL;
  for (uint32_t i = 0; i < array->length; i++)
    args[i] = dense_get(array, i);
  return args;
}

tsv tsllvm_rt_invoke_spread(tsv callee, tsv receiver, tsv list,
                            const uint8_t *label, int64_t length) {
  tsv *args = spread_arguments(list);
  uint64_t count = ((tsarray *)as_object(list))->length;
  tsv result = tsllvm_rt_invoke(callee, receiver, args, count, label, length);
  free(args);
  return result;
}

tsv tsllvm_rt_construct_spread(tsv callee, tsv list, const uint8_t *label,
                               int64_t length) {
  tsv *args = spread_arguments(list);
  uint64_t count = ((tsarray *)as_object(list))->length;
  tsv result = tsllvm_rt_construct(callee, args, count, label, length);
  free(args);
  return result;
}

tsv tsllvm_rt_super_spread(tsv base, tsv constructor, tsv new_target, tsv *cell,
                           tsv list) {
  tsv *args = spread_arguments(list);
  uint64_t count = ((tsarray *)as_object(list))->length;
  tsv result =
      tsllvm_rt_super_call(base, constructor, new_target, cell, args, count);
  free(args);
  return result;
}

tsv tsllvm_rt_rest(const tsv *args, uint64_t count, uint64_t start) {
  tsv result = tsllvm_rt_array_new();
  for (uint64_t i = start; i < count; i++)
    if (tsllvm_rt_array_append(result, args[i]) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  return result;
}
