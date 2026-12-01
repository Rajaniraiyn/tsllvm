// Included after the shared object dispatch. Native methods use the same
// [[Get]], [[Set]], [[HasProperty]] and [[Delete]] paths as compiled code.

static bool strict_eq(tsv a, tsv b);

static RT_COLD void array_callback_error(tsv callback) {
  if (is_str(callback)) {
    tsstr *string = as_str(callback);
    if (string->len > 100)
      PROPERTY_ERROR(ascii("string \""), str_copy_units(string->units, 100),
                     ascii("<...>\" is not a function"));
    else
      PROPERTY_ERROR(ascii("string \""), string, ascii("\" is not a function"));
  } else if (is_num(callback) || callback == TSV_TRUE ||
             callback == TSV_FALSE || callback == TSV_NULL) {
    const char *type = is_num(callback)       ? "number "
                       : callback == TSV_NULL ? "object "
                                              : "boolean ";
    PROPERTY_ERROR(ascii(type), diagnostic_value(callback),
                   ascii(" is not a function"));
  } else if (is_bigint(callback)) {
    type_error("bigint is not a function");
  } else if (is_symbol(callback)) {
    type_error("symbol is not a function");
  } else {
    type_error(is_object(callback) ? "object is not a function"
                                   : "undefined is not a function");
  }
}

static tsv array_argument(const tsv *args, uint64_t n, uint64_t index) {
  return index < n ? args[index] : TSV_UNDEFINED;
}

static bool array_length_of(tsv value, uint64_t *length, const char *method) {
  if (nullish(value)) {
    if (method)
      PROPERTY_ERROR(ascii(method), ascii(" called on null or undefined"));
    else
      type_error("Cannot convert undefined or null to object");
    return false;
  }
  tsv raw = is_str(value) ? from_d(as_str(value)->len)
                          : get_property(value, key_length());
  return to_length(raw, length);
}

static bool array_like_list_length(tsv value, uint64_t *length) {
  if (!is_object(value)) {
    type_error("CreateListFromArrayLike called on non-object");
    return false;
  }
  if (!array_length_of(value, length, NULL))
    return false;
  // Node caps the backing list at V8's FixedArray::kMaxLength.
  if (*length > 128 * 1024 * 1024) {
    invalid_array_length();
    return false;
  }
  return true;
}

static bool array_position(tsv value, uint64_t length, uint64_t *index) {
  double number;
  if (!numeric_value(value, &number))
    return false;
  number = integer_or_zero(number);
  if (number < 0)
    number += (double)length;
  *index = (uint64_t)fmin(fmax(number, 0), (double)length);
  return true;
}

static tsv indexed_get(tsv receiver, uint64_t index, bool skip_missing) {
  if (is_array(receiver)) {
    tsarray *array = (tsarray *)as_object(receiver);
    if (index < array->extent && dense_has(array, (uint32_t)index))
      return dense_get(array, (uint32_t)index);
  }
  if (is_str(receiver) && index < as_str(receiver)->len)
    return from_str(str_copy_units(as_str(receiver)->units + index, 1));
  if (is_plain_object(receiver) && is_typed_array(as_object(receiver))) {
    // A missing integer-indexed element cannot come from the prototype.
    tsv value = typed_array_get((tsview *)as_object(receiver), index);
    return skip_missing && value == TSV_UNDEFINED ? TSV_HOLE : value;
  }
  tsstr *key = num_to_str((double)index);
  tsv base = is_object(receiver) ? receiver : primitive_prototype(receiver);
  return get_property_impl(base, key, receiver, NULL, skip_missing, NULL);
}

static bool indexed_set(tsv receiver, uint64_t index, tsv value) {
  return tsllvm_rt_object_set_number_key(receiver, from_d((double)index), value,
                                         1) != TSV_EXCEPTION;
}

static bool indexed_delete(tsv receiver, uint64_t index) {
  tsv key = from_str(num_to_str((double)index));
  return tsllvm_rt_object_delete(receiver, key, 1) != TSV_EXCEPTION;
}

static bool indexed_move(tsv receiver, uint64_t from, uint64_t to) {
  tsv value = indexed_get(receiver, from, true);
  if (value == TSV_HOLE)
    return indexed_delete(receiver, to);
  return value != TSV_EXCEPTION && indexed_set(receiver, to, value);
}

static bool put_length(tsv receiver, uint64_t length) {
  return tsllvm_rt_object_set(receiver, from_str(key_length()), from_d(length),
                              1) != TSV_EXCEPTION;
}

static bool create_element(tsv receiver, uint64_t index, tsv value) {
  tsobject *object = as_object(receiver);
  if (is_array(receiver) && index < UINT32_MAX) {
    element_define((tsarray *)object, NULL, (uint32_t)index, value);
  } else {
    tsstr *key = num_to_str((double)index);
    requested_descriptor desc = {.present = HAS_VALUE | DATA_PROPERTY,
                                 .flags = DATA_PROPERTY,
                                 .value = value};
    return define_own_or_throw(receiver, key, desc) != TSV_EXCEPTION;
  }
  return true;
}

static tsv fresh_array(uint64_t length) {
  if (length > UINT32_MAX)
    return invalid_array_length();
  return array_new(array_prototype, (uint32_t)length);
}

static tsstr *well_known_species(void);
static tsstr *well_known_isConcatSpreadable(void);
static tsstr *well_known_unscopables(void);

static tsv species_array(tsv original, uint64_t length) {
  tsv array = is_array_exotic(original, "IsArray");
  if (array == TSV_EXCEPTION)
    return array;
  if (array == TSV_TRUE) {
    tsv constructor = get_property(original, key_constructor());
    if (constructor == TSV_EXCEPTION)
      return constructor;
    if (is_constructor(constructor)) {
      tsrealm *realm = get_function_realm(constructor);
      if (!realm)
        return TSV_EXCEPTION;
      if (realm != current_realm() &&
          constructor == REALM_STORAGE(realm, array_constructor))
        constructor = TSV_UNDEFINED;
    }
    if (is_object(constructor)) {
      constructor = get_property(constructor, well_known_species());
      if (constructor == TSV_EXCEPTION)
        return constructor;
      if (constructor == TSV_NULL)
        constructor = TSV_UNDEFINED;
    }
    if (constructor != TSV_UNDEFINED && constructor != array_constructor) {
      if (!is_constructor(constructor)) {
        type_error("object.constructor[Symbol.species] is not a constructor");
        return TSV_EXCEPTION;
      }
      tsv size = from_d((double)length);
      return construct(constructor, constructor, &size, 1);
    }
  }
  return fresh_array(length);
}

static tsv array_call(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target) {
  (void)receiver;
  tsv prototype = array_prototype;
  if (new_target != TSV_UNDEFINED && new_target != self) {
    prototype = CONSTRUCTOR_PROTOTYPE(new_target, array_prototype);
    if (prototype == TSV_EXCEPTION)
      return prototype;
  }
  if (n == 1 && is_num(args[0])) {
    double length = to_d(args[0]);
    if (!(length >= 0 && length <= UINT32_MAX && trunc(length) == length))
      return invalid_array_length();
    return array_new(prototype, (uint32_t)length);
  }
  if (n > UINT32_MAX)
    return invalid_array_length();
  tsv result = array_new(prototype, (uint32_t)n);
  for (uint64_t i = 0; i < n; i++)
    create_element(result, i, args[i]);
  return result;
}

static tsv array_is_array(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          tsv new_target __attribute__((unused))) {
  (void)self;
  (void)receiver;
  return is_array_exotic(array_argument(args, n, 0), "IsArray");
}

static tsv array_form_result(tsv receiver, uint64_t length, bool iterable) {
  if (!is_constructor(receiver))
    return fresh_array(length);
  tsv size = from_d((double)length);
  return tsllvm_rt_construct(receiver, &size, !iterable,
                             (const uint8_t *)"Array", 5);
}

static tsv array_of(tsv self, tsv receiver, const tsv *args, uint64_t n,
                    tsv new_target __attribute__((unused))) {
  (void)self;
  tsv result = array_form_result(receiver, n, false);
  if (result == TSV_EXCEPTION)
    return result;
  for (uint64_t i = 0; i < n; i++)
    if (!create_element(result, i, args[i]))
      return TSV_EXCEPTION;
  return put_length(result, n) ? result : TSV_EXCEPTION;
}

static tsv string_iterator_next(tsstr *string, uint32_t *index) {
  uint32_t start = *index;
  string_code_point(string, index);
  return from_str(string_slice(string, start, *index));
}

#include "tsllvm_iterators.c"

static tsv array_push(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target __attribute__((unused))) {
  (void)self;
  receiver = to_object(receiver);
  uint64_t length;
  if (receiver == TSV_EXCEPTION || !array_length_of(receiver, &length, NULL))
    return TSV_EXCEPTION;
  if (n > MAX_SAFE_LENGTH - length) {
    PROPERTY_ERROR(ascii("Pushing "), num_to_str((double)n),
                   ascii(" elements on an array-like of length "),
                   num_to_str((double)length),
                   ascii(" is disallowed, as the total surpasses 2**53-1"));
    return TSV_EXCEPTION;
  }
  for (uint64_t i = 0; i < n; i++)
    if (!indexed_set(receiver, length + i, args[i]))
      return TSV_EXCEPTION;
  return put_length(receiver, length + n) ? from_d(length + n) : TSV_EXCEPTION;
}

static tsv array_remove_end(tsv receiver, bool shift) {
  receiver = to_object(receiver);
  uint64_t length;
  if (receiver == TSV_EXCEPTION || !array_length_of(receiver, &length, NULL))
    return TSV_EXCEPTION;
  if (!length)
    return put_length(receiver, 0) ? TSV_UNDEFINED : TSV_EXCEPTION;
  tsv result = indexed_get(receiver, shift ? 0 : length - 1, false);
  if (result == TSV_EXCEPTION)
    return result;
  if (shift)
    for (uint64_t i = 1; i < length; i++)
      if (!indexed_move(receiver, i, i - 1))
        return TSV_EXCEPTION;
  return indexed_delete(receiver, length - 1) &&
                 put_length(receiver, length - 1)
             ? result
             : TSV_EXCEPTION;
}

static tsv array_pop(tsv self, tsv receiver, const tsv *args, uint64_t n,
                     tsv new_target __attribute__((unused))) {
  (void)self;
  (void)args;
  (void)n;
  return array_remove_end(receiver, false);
}

static tsv array_shift(tsv self, tsv receiver, const tsv *args, uint64_t n,
                       tsv new_target __attribute__((unused))) {
  (void)self;
  (void)args;
  (void)n;
  return array_remove_end(receiver, true);
}

static bool array_resize_gap(tsv receiver, uint64_t length, uint64_t start,
                             uint64_t removed, const tsv *inserted,
                             uint64_t count) {
  if (count < removed) {
    for (uint64_t i = start + removed; i < length; i++)
      if (!indexed_move(receiver, i, i - removed + count))
        return false;
    for (uint64_t i = length; i > length - removed + count; i--)
      if (!indexed_delete(receiver, i - 1))
        return false;
  } else if (count > removed) {
    for (uint64_t i = length; i > start + removed; i--)
      if (!indexed_move(receiver, i - 1, i - 1 - removed + count))
        return false;
  }
  for (uint64_t i = 0; i < count; i++)
    if (!indexed_set(receiver, start + i, inserted[i]))
      return false;
  return put_length(receiver, length - removed + count);
}

static tsv array_unshift(tsv self, tsv receiver, const tsv *args, uint64_t n,
                         tsv new_target __attribute__((unused))) {
  (void)self;
  receiver = to_object(receiver);
  uint64_t length;
  if (receiver == TSV_EXCEPTION || !array_length_of(receiver, &length, NULL))
    return TSV_EXCEPTION;
  if (n > MAX_SAFE_LENGTH - length) {
    type_error("Invalid array length");
    return TSV_EXCEPTION;
  }
  return array_resize_gap(receiver, length, 0, 0, args, n) ? from_d(length + n)
                                                           : TSV_EXCEPTION;
}

static bool array_copy(tsv target, uint64_t offset, tsv source, uint64_t start,
                       uint64_t length) {
  for (uint64_t i = 0; i < length; i++) {
    tsv value = indexed_get(source, start + i, true);
    if (value == TSV_EXCEPTION)
      return false;
    if (value != TSV_HOLE && !create_element(target, offset + i, value))
      return false;
  }
  return true;
}

static tsv array_slice(tsv self, tsv receiver, const tsv *args, uint64_t n,
                       tsv new_target __attribute__((unused))) {
  (void)self;
  uint64_t length, start, end;
  if (!array_length_of(receiver, &length, NULL) ||
      !array_position(array_argument(args, n, 0), length, &start))
    return TSV_EXCEPTION;
  tsv last = array_argument(args, n, 1);
  end = length;
  if (last != TSV_UNDEFINED && !array_position(last, length, &end))
    return TSV_EXCEPTION;
  uint64_t count = end > start ? end - start : 0;
  tsv result = species_array(receiver, count);
  return result != TSV_EXCEPTION &&
                 array_copy(result, 0, receiver, start, count)
             ? result
             : TSV_EXCEPTION;
}

static bool array_splice_range(tsv receiver, const tsv *args, uint64_t n,
                               uint64_t *length, uint64_t *start,
                               uint64_t *removed) {
  if (!array_length_of(receiver, length, NULL) ||
      !array_position(array_argument(args, n, 0), *length, start))
    return false;
  *removed = 0;
  if (n == 1) {
    *removed = *length - *start;
  } else if (n >= 2) {
    double raw;
    if (!numeric_value(args[1], &raw))
      return false;
    *removed = (uint64_t)fmin(fmax(raw, 0), (double)(*length - *start));
  }
  return true;
}

static tsv array_splice(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        tsv new_target __attribute__((unused))) {
  (void)self;
  receiver = to_object(receiver);
  uint64_t length, start, removed;
  if (receiver == TSV_EXCEPTION ||
      !array_splice_range(receiver, args, n, &length, &start, &removed))
    return TSV_EXCEPTION;
  uint64_t count = n > 2 ? n - 2 : 0;
  if (count > MAX_SAFE_LENGTH - (length - removed)) {
    type_error("Invalid array length");
    return TSV_EXCEPTION;
  }
  tsv result = species_array(receiver, removed);
  return result != TSV_EXCEPTION &&
                 array_copy(result, 0, receiver, start, removed) &&
                 put_length(result, removed) &&
                 array_resize_gap(receiver, length, start, removed,
                                  count ? args + 2 : NULL, count)
             ? result
             : TSV_EXCEPTION;
}

static tsv array_concat(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        tsv new_target __attribute__((unused))) {
  (void)self;
  if (nullish(receiver)) {
    type_error("Array.prototype.concat called on null or undefined");
    return TSV_EXCEPTION;
  }
  tsv result = species_array(receiver, 0);
  if (result == TSV_EXCEPTION)
    return result;
  uint64_t offset = 0;
  for (uint64_t i = 0; i <= n; i++) {
    tsv value = i ? args[i - 1] : receiver;
    tsv spread = is_object(value)
                     ? get_property(value, well_known_isConcatSpreadable())
                     : TSV_FALSE;
    if (spread == TSV_UNDEFINED)
      spread = is_array_exotic(value, "IsArray");
    if (spread == TSV_EXCEPTION)
      return spread;
    if (truthy(spread)) {
      uint64_t length;
      if (!array_length_of(value, &length, NULL))
        return TSV_EXCEPTION;
      if (length > MAX_SAFE_LENGTH - offset) {
        type_error("Invalid array length");
        return TSV_EXCEPTION;
      }
      if (!array_copy(result, offset, value, 0, length))
        return TSV_EXCEPTION;
      offset += length;
    } else {
      if (!create_element(result, offset++, value))
        return TSV_EXCEPTION;
    }
  }
  return put_length(result, offset) ? result : TSV_EXCEPTION;
}

typedef struct tsjoin_frame {
  struct tsjoin_frame *parent;
  tsv receiver;
} tsjoin_frame;

static tsjoin_frame *active_join;

STATIC_STR(array_join_separator, ",")
STATIC_STR(array_join_key, "join")
STATIC_STR(array_locale_string_key, "toLocaleString")

static tsv invoke_locale_property(tsv receiver, tsstr *key, const tsv *args,
                                  uint64_t count) {
  tsv method = get_property(receiver, key);
  if (method == TSV_EXCEPTION)
    return method;
  if (!is_function(method)) {
    array_callback_error(method);
    return TSV_EXCEPTION;
  }
  return call_js(method, receiver, args, count);
}

static tsv join_elements(tsv receiver, uint64_t length, tsstr *separator,
                         const tsv *locale_args) {
  for (tsjoin_frame *frame = active_join; frame; frame = frame->parent)
    if (frame->receiver == receiver)
      return from_str(empty_string());
  tsjoin_frame frame = {active_join, receiver};
  active_join = &frame;
  bool success = false;
  tsstr_builder builder = {0};
  for (uint64_t i = 0; i < length; i++) {
    if (i && !str_builder_append_string(&builder, separator))
      goto done;
    tsv value = indexed_get(receiver, i, false);
    if (value == TSV_EXCEPTION)
      goto done;
    if (!nullish(value)) {
      if (locale_args)
        value = invoke_locale_property(value, array_locale_string_key(),
                                       locale_args, 2);
      if (value == TSV_EXCEPTION)
        goto done;
      tsstr *part = to_string(value);
      if (!part || !str_builder_append_string(&builder, part))
        goto done;
    }
  }
  success = true;
done:
  active_join = frame.parent;
  return str_builder_finish(&builder, success);
}

static tsv array_join(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target __attribute__((unused))) {
  (void)self;
  uint64_t length;
  if (!array_length_of(receiver, &length, NULL))
    return TSV_EXCEPTION;
  tsv delimiter = array_argument(args, n, 0);
  tsstr *separator = delimiter == TSV_UNDEFINED ? array_join_separator()
                                                : to_string(delimiter);
  return separator ? join_elements(receiver, length, separator, NULL)
                   : TSV_EXCEPTION;
}

static tsv array_tostring(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          tsv new_target __attribute__((unused))) {
  if (nullish(receiver)) {
    type_error("Cannot convert undefined or null to object");
    return TSV_EXCEPTION;
  }
  tsv join = get_property(receiver, array_join_key());
  if (join == TSV_EXCEPTION)
    return join;
  if (is_function(join))
    return enter_callable(join, receiver, NULL, 0, TSV_UNDEFINED);
  return object_tostring(self, receiver, args, n, TSV_UNDEFINED);
}

typedef enum { SEARCH_INDEX, SEARCH_LAST, SEARCH_INCLUDES } tssearch_kind;

static tsv array_search(tsv receiver, const tsv *args, uint64_t n,
                        tssearch_kind kind) {
  bool backwards = kind == SEARCH_LAST;
  bool includes = kind == SEARCH_INCLUDES;
  const char *name = backwards  ? NULL
                     : includes ? NULL
                                : "Array.prototype.indexOf";
  uint64_t length;
  tsv absent = includes ? TSV_FALSE : from_d(-1);
  if (!array_length_of(receiver, &length, name))
    return TSV_EXCEPTION;
  if (!length)
    return absent;
  double position = backwards ? (double)(length - 1) : 0;
  if (n > 1) {
    if (!numeric_value(args[1], &position))
      return TSV_EXCEPTION;
    position = integer_or_zero(position);
    if (position < 0)
      position += (double)length;
  }
  position =
      backwards ? fmin(position, (double)(length - 1)) : fmax(position, 0);
  if (position < 0 || position >= (double)length)
    return absent;
  tsv needle = array_argument(args, n, 0);
  for (uint64_t i = (uint64_t)position; i < length; i += backwards ? -1 : 1) {
    tsv value = indexed_get(receiver, i, !includes);
    if (value == TSV_EXCEPTION)
      return value;
    if (value != TSV_HOLE && (strict_eq(value, needle) ||
                              (includes && is_num(needle) && is_num(value) &&
                               isnan(to_d(needle)) && isnan(to_d(value)))))
      return includes ? TSV_TRUE : from_d((double)i);
  }
  return absent;
}

#define ARRAY_SEARCH(name, kind)                                               \
  static tsv name(tsv self, tsv receiver, const tsv *args, uint64_t n,         \
                  tsv new_target __attribute__((unused))) {                    \
    (void)self;                                                                \
    return array_search(receiver, args, n, kind);                              \
  }

ARRAY_SEARCH(array_index_of, SEARCH_INDEX)
ARRAY_SEARCH(array_last_index_of, SEARCH_LAST)
ARRAY_SEARCH(array_includes, SEARCH_INCLUDES)

#undef ARRAY_SEARCH

static tsv array_reverse(tsv self, tsv receiver, const tsv *args, uint64_t n,
                         tsv new_target __attribute__((unused))) {
  (void)self;
  (void)args;
  (void)n;
  receiver = to_object(receiver);
  uint64_t length;
  if (receiver == TSV_EXCEPTION || !array_length_of(receiver, &length, NULL))
    return TSV_EXCEPTION;
  for (uint64_t i = 0; i < length / 2; i++) {
    uint64_t j = length - i - 1;
    tsv lower = indexed_get(receiver, i, true);
    if (lower == TSV_EXCEPTION)
      return lower;
    tsv upper = indexed_get(receiver, j, true);
    if (upper == TSV_EXCEPTION)
      return upper;
    if (lower == TSV_HOLE) {
      if (upper != TSV_HOLE &&
          (!indexed_set(receiver, i, upper) || !indexed_delete(receiver, j)))
        return TSV_EXCEPTION;
    } else if (upper == TSV_HOLE) {
      if (!indexed_delete(receiver, i) || !indexed_set(receiver, j, lower))
        return TSV_EXCEPTION;
    } else if (!indexed_set(receiver, i, upper) ||
               !indexed_set(receiver, j, lower)) {
      return TSV_EXCEPTION;
    }
  }
  return receiver;
}

static tsv array_fill(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target __attribute__((unused))) {
  (void)self;
  receiver = to_object(receiver);
  uint64_t length, start, end;
  if (receiver == TSV_EXCEPTION || !array_length_of(receiver, &length, NULL) ||
      !array_position(array_argument(args, n, 1), length, &start))
    return TSV_EXCEPTION;
  end = length;
  tsv limit = array_argument(args, n, 2);
  if (limit != TSV_UNDEFINED && !array_position(limit, length, &end))
    return TSV_EXCEPTION;
  for (uint64_t i = start; i < end; i++)
    if (!indexed_set(receiver, i, array_argument(args, n, 0)))
      return TSV_EXCEPTION;
  return receiver;
}

static tsv array_at(tsv self, tsv receiver, const tsv *args, uint64_t n,
                    tsv new_target __attribute__((unused))) {
  (void)self;
  uint64_t length;
  double index;
  if (!array_length_of(receiver, &length, NULL) ||
      !numeric_value(array_argument(args, n, 0), &index))
    return TSV_EXCEPTION;
  index = integer_or_zero(index);
  if (index < 0)
    index += (double)length;
  return index < 0 || index >= (double)length
             ? TSV_UNDEFINED
             : indexed_get(receiver, (uint64_t)index, false);
}

typedef enum {
  VISIT_EACH,
  VISIT_MAP,
  VISIT_FILTER,
  VISIT_REDUCE,
  VISIT_REDUCE_RIGHT,
  VISIT_SOME,
  VISIT_EVERY,
  VISIT_FIND,
  VISIT_FIND_INDEX,
  VISIT_FIND_LAST,
  VISIT_FIND_LAST_INDEX,
  VISIT_FLAT_MAP,
} tsvisit_kind;

static bool flatten_into(tsv target, uint64_t *out, tsv source, uint64_t length,
                         double depth, unsigned nesting);

static tsv array_visit_object(tsv receiver, const tsv *args, uint64_t n,
                              tsvisit_kind kind, const char *method) {
  uint64_t length;
  if (!array_length_of(receiver, &length,
                       kind == VISIT_FLAT_MAP ? NULL : method))
    return TSV_EXCEPTION;
  tsv callback = array_argument(args, n, 0);
  if (!is_function(callback)) {
    array_callback_error(callback);
    return TSV_EXCEPTION;
  }
  tsv second = array_argument(args, n, 1);
  bool backwards = kind == VISIT_FIND_LAST || kind == VISIT_FIND_LAST_INDEX ||
                   kind == VISIT_REDUCE_RIGHT;
  bool find = kind >= VISIT_FIND && kind <= VISIT_FIND_LAST_INDEX;
  bool reduce = kind == VISIT_REDUCE || kind == VISIT_REDUCE_RIGHT;
  bool initialized = n > 1;
  tsv accumulator = second;
  uint64_t out = 0;
  tsv target = TSV_UNDEFINED;
  if (kind == VISIT_MAP || kind == VISIT_FILTER || kind == VISIT_FLAT_MAP) {
    target = species_array(receiver, kind == VISIT_MAP ? length : 0);
    if (target == TSV_EXCEPTION)
      return target;
  }
  for (uint64_t step = 0; step < length; step++) {
    uint64_t i = backwards ? length - step - 1 : step;
    tsv value = indexed_get(receiver, i, !find);
    if (value == TSV_EXCEPTION)
      return value;
    if (value == TSV_HOLE)
      continue;
    tsv index = from_d((double)i);
    if (reduce) {
      if (initialized) {
        tsv inputs[] = {accumulator, value, index, receiver};
        accumulator = call_js(callback, TSV_UNDEFINED, inputs, 4);
        if (accumulator == TSV_EXCEPTION)
          return accumulator;
      } else {
        accumulator = value;
        initialized = true;
      }
      continue;
    }
    tsv inputs[] = {value, index, receiver};
    tsv mapped = call_js(callback, second, inputs, 3);
    if (mapped == TSV_EXCEPTION)
      return mapped;
    switch (kind) {
    case VISIT_MAP:
      if (!create_element(target, i, mapped))
        return TSV_EXCEPTION;
      break;
    case VISIT_FILTER:
      if (truthy(mapped) && !create_element(target, out++, value))
        return TSV_EXCEPTION;
      break;
    case VISIT_SOME:
      if (truthy(mapped))
        return TSV_TRUE;
      break;
    case VISIT_EVERY:
      if (!truthy(mapped))
        return TSV_FALSE;
      break;
    case VISIT_FIND:
    case VISIT_FIND_LAST:
      if (truthy(mapped))
        return value;
      break;
    case VISIT_FIND_INDEX:
    case VISIT_FIND_LAST_INDEX:
      if (truthy(mapped))
        return index;
      break;
    case VISIT_FLAT_MAP: {
      tsv array = is_array_exotic(mapped, "IsArray");
      if (array == TSV_EXCEPTION)
        return array;
      if (array == TSV_TRUE) {
        uint64_t length;
        if (!array_length_of(mapped, &length, NULL) ||
            !flatten_into(target, &out, mapped, length, 0, 0))
          return TSV_EXCEPTION;
      } else if (!create_element(target, out++, mapped)) {
        return TSV_EXCEPTION;
      }
      break;
    }
    default:
      break;
    }
  }
  if (reduce) {
    if (!initialized) {
      type_error("Reduce of empty array with no initial value");
      return TSV_EXCEPTION;
    }
    return accumulator;
  }
  switch (kind) {
  case VISIT_SOME:
    return TSV_FALSE;
  case VISIT_EVERY:
    return TSV_TRUE;
  case VISIT_FIND_INDEX:
  case VISIT_FIND_LAST_INDEX:
    return from_d(-1);
  default:
    return target;
  }
}

static tsv array_visit(tsv receiver, const tsv *args, uint64_t n,
                       tsvisit_kind kind, const char *method) {
  if (is_object(receiver) || nullish(receiver))
    return array_visit_object(receiver, args, n, kind, method);

  tsv object = box_primitive(receiver);
  if (object == TSV_EXCEPTION)
    return object;
#ifndef TSLLVM_CONSOLE_COMPILER
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, &object, 1, HEAP_ROOT_BOXED);
#endif
  tsv result = array_visit_object(object, args, n, kind, method);
#ifndef TSLLVM_CONSOLE_COMPILER
  tsllvm_rt_heap_pop_roots(&roots);
#endif
  return result;
}

#define ARRAY_VISIT(native_name, js_name, kind)                                \
  static tsv native_name(tsv self, tsv receiver, const tsv *args, uint64_t n,  \
                         tsv new_target __attribute__((unused))) {             \
    (void)self;                                                                \
    return array_visit(receiver, args, n, kind, "Array.prototype." js_name);   \
  }

ARRAY_VISIT(array_for_each, "forEach", VISIT_EACH)
ARRAY_VISIT(array_map, "map", VISIT_MAP)
ARRAY_VISIT(array_filter, "filter", VISIT_FILTER)
ARRAY_VISIT(array_reduce, "reduce", VISIT_REDUCE)
ARRAY_VISIT(array_reduce_right, "reduceRight", VISIT_REDUCE_RIGHT)
ARRAY_VISIT(array_some, "some", VISIT_SOME)
ARRAY_VISIT(array_every, "every", VISIT_EVERY)
ARRAY_VISIT(array_find, "find", VISIT_FIND)
ARRAY_VISIT(array_find_index, "findIndex", VISIT_FIND_INDEX)
ARRAY_VISIT(array_find_last, "findLast", VISIT_FIND_LAST)
ARRAY_VISIT(array_find_last_index, "findLastIndex", VISIT_FIND_LAST_INDEX)
ARRAY_VISIT(array_flat_map, "flatMap", VISIT_FLAT_MAP)

#undef ARRAY_VISIT

static bool flatten_into(tsv target, uint64_t *out, tsv source, uint64_t length,
                         double depth, unsigned nesting) {
  if (nesting >= 4096) {
    range_error("Maximum call stack size exceeded");
    return false;
  }
  for (uint64_t i = 0; i < length; i++) {
    tsv value = indexed_get(source, i, true);
    if (value == TSV_EXCEPTION)
      return false;
    if (value == TSV_HOLE)
      continue;
    tsv array = depth > 0 ? is_array_exotic(value, "IsArray") : TSV_FALSE;
    if (array == TSV_EXCEPTION)
      return false;
    if (array == TSV_TRUE) {
      uint64_t length;
      if (!array_length_of(value, &length, NULL) ||
          !flatten_into(target, out, value, length, depth - 1, nesting + 1))
        return false;
    } else {
      if (*out >= MAX_SAFE_LENGTH) {
        type_error("Flattened array exceeds the maximum supported length");
        return false;
      }
      if (!create_element(target, (*out)++, value))
        return false;
    }
  }
  return true;
}

static tsv array_flat(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target __attribute__((unused))) {
  (void)self;
  uint64_t length;
  if (!array_length_of(receiver, &length, NULL))
    return TSV_EXCEPTION;
  double depth = 1;
  tsv arg = array_argument(args, n, 0);
  if (arg != TSV_UNDEFINED && !numeric_value(arg, &depth))
    return TSV_EXCEPTION;
  tsv target = species_array(receiver, 0);
  uint64_t out = 0;
  return target != TSV_EXCEPTION &&
                 flatten_into(target, &out, receiver, length, trunc(depth), 0)
             ? target
             : TSV_EXCEPTION;
}

#include "tsllvm_array_sort.h"

static tsv array_copy_receiver(tsv receiver) {
  // Strings have own length and indexed data for every read made by the copy.
  return is_object(receiver) || is_str(receiver) ? receiver
                                                 : box_primitive(receiver);
}

static tsv array_sort_mode(tsv receiver, tsv compare, bool copy) {
  if (compare != TSV_UNDEFINED && !is_function(compare))
    return sort_comparator_error(compare);
  receiver = copy ? array_copy_receiver(receiver) : to_object(receiver);
  uint64_t length;
  if (receiver == TSV_EXCEPTION || !array_length_of(receiver, &length, NULL))
    return TSV_EXCEPTION;
  tsv target = copy ? fresh_array(length) : receiver;
  if (target == TSV_EXCEPTION)
    return target;
  tsv *values = NULL;
  size_t count = 0, capacity = 0;
  uint64_t undef = 0;
  tsv result = TSV_EXCEPTION;
  for (uint64_t i = 0; i < length; i++) {
    tsv value = indexed_get(receiver, i, !copy);
    if (value == TSV_EXCEPTION)
      goto done;
    if (value == TSV_HOLE)
      continue;
    if (value == TSV_UNDEFINED) {
      undef++;
      continue;
    }
    if (count == capacity) {
      capacity = capacity ? capacity * 2 : 8;
      values = xrealloc(values, capacity * sizeof *values);
    }
    values[count++] = value;
  }
  if (!stable_sort(values, count, compare))
    goto done;
  if (copy) {
    for (size_t i = 0; i < count; i++)
      create_element(target, i, values[i]);
    for (uint64_t i = count; i < length; i++)
      create_element(target, i, TSV_UNDEFINED);
    result = target;
    goto done;
  }
  for (size_t i = 0; i < count; i++)
    if (!indexed_set(receiver, i, values[i]))
      goto done;
  for (uint64_t i = count; i < count + undef; i++)
    if (!indexed_set(receiver, i, TSV_UNDEFINED))
      goto done;
  for (uint64_t i = count + undef; i < length; i++)
    if (!indexed_delete(receiver, i))
      goto done;
  result = receiver;
done:
  free(values);
  return result;
}

static tsv array_sort(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target __attribute__((unused))) {
  (void)self;
  return array_sort_mode(receiver, array_argument(args, n, 0), false);
}

#include "tsllvm_array_copy.c"

typedef struct tsarray_intrinsic {
  tsnative_method method;
  tswatchpoint lookup;
  bool on_prototype;
} tsarray_intrinsic;

enum {
#define ARRAY_METHOD(owner, name, arity, entry, effects) ARRAY_INTR_##name,
#include "tsllvm_intrinsics.def"
#undef ARRAY_METHOD
  ARRAY_INTR_COUNT
};

static tsarray_intrinsic primary_array_intrinsics[] = {
#define ARRAY_OWNER_Prototype true
#define ARRAY_OWNER_Static false
#define ARRAY_METHOD(owner, js_name, js_arity, handler, effects)               \
  {.method = {#js_name, js_arity, handler, 0},                                 \
   .on_prototype = ARRAY_OWNER_##owner},
#include "tsllvm_intrinsics.def"
#undef ARRAY_METHOD
#undef ARRAY_OWNER_Prototype
#undef ARRAY_OWNER_Static
};

static tsarray_intrinsic *realm_array_intrinsics(void) {
  return current_realm() == &primary_realm ? primary_array_intrinsics
                                           : active_realm->array_methods;
}

static void install_array_intrinsics(void) {
  if (current_realm() != &primary_realm) {
    active_realm->array_methods =
        heap_alloc_layout(sizeof primary_array_intrinsics, HEAP_LEAF);
    for (unsigned i = 0; i < ARRAY_INTR_COUNT; ++i) {
      const tsarray_intrinsic *original = &primary_array_intrinsics[i];
      active_realm->array_methods[i] = (tsarray_intrinsic){
          .method = {.name = original->method.name,
                     .arity = original->method.arity,
                     .entry = original->method.entry,
                     .value =
                         native(original->method.entry, original->method.name,
                                original->method.arity)},
          .on_prototype = original->on_prototype};
    }
  }
  for (unsigned i = 0; i < ARRAY_INTR_COUNT; i++) {
    tsarray_intrinsic *method = &realm_array_intrinsics()[i];
    tsv holder = method->on_prototype ? array_prototype : array_constructor;
    tsstr *key = ascii(method->method.name);
    define(as_object(holder), key, (uintptr_t)&method->method,
           WRITABLE | CONFIGURABLE | NATIVE_PROPERTY);
    watch_property(as_object(holder), key, &method->lookup);
  }
  static const char *const unscopable_names[] = {
      "at",         "copyWithin", "entries",   "fill",
      "find",       "findIndex",  "findLast",  "findLastIndex",
      "flat",       "flatMap",    "includes",  "keys",
      "toReversed", "toSorted",   "toSpliced", "values",
  };
  tsv unscopables = object_new(TSV_NULL, TSV_HEAP_OBJECT);
  for (size_t i = 0; i < sizeof unscopable_names / sizeof *unscopable_names;
       i++)
    define(as_object(unscopables), ascii(unscopable_names[i]), TSV_TRUE,
           WRITABLE | ENUMERABLE | CONFIGURABLE);
  define(as_object(array_prototype), well_known_unscopables(), unscopables,
         CONFIGURABLE);
}

tsv tsllvm_rt_array_method(tsv receiver, tsv key, uint64_t id,
                           uint64_t *cache) {
  if (id < ARRAY_INTR_COUNT && is_object(receiver)) {
    tsarray_intrinsic *method = &realm_array_intrinsics()[id];
    tsv holder = method->on_prototype ? array_prototype : array_constructor;
    tsobject *obj = as_object(receiver);
    if (method->lookup.valid && is_str(key) &&
        str_eq(as_str(key), method->lookup.key) &&
        (receiver == holder ||
         (obj->properties.prototype == holder &&
          own_slot(obj, method->lookup.key) == MISSING_SLOT)))
      return materialize_native(&method->method);
  }
  return tsllvm_rt_object_get(receiver, key, cache);
}

tsv tsllvm_rt_array_direct(tsv receiver, const tsv *args, uint64_t n,
                           uint64_t id) {
  switch (id) {
#define ARRAY_METHOD(owner, name, arity, entry, effects)                       \
  case ARRAY_INTR_##name:                                                      \
    return entry(TSV_UNDEFINED, receiver, args, n, TSV_UNDEFINED);
#include "tsllvm_intrinsics.def"
#undef ARRAY_METHOD
  }
  abort();
}

tsv tsllvm_rt_array_invoke(tsv callee, tsv receiver, const tsv *args,
                           uint64_t n, const uint8_t *label, int64_t length,
                           uint64_t id) {
  // Lookup already ran before evaluating the arguments. They may change the
  // property, but the call must still use the captured callable.
  if (id < ARRAY_INTR_COUNT && is_function(callee) &&
      callee == realm_array_intrinsics()[id].method.value)
    return tsllvm_rt_array_direct(receiver, args, n, id);
  return tsllvm_rt_invoke(callee, receiver, args, n, label, length);
}

tsv tsllvm_rt_array_constructor(void) {
  if (!array_constructor)
    init_intrinsics();
  if (!array_constructor) {
    array_prototype = array_new(object_prototype, 0);
    array_constructor = native(array_call, "Array", 1);
    init_function(array_constructor);
    define(as_object(array_constructor), key_prototype(), array_prototype, 0);
    define(as_object(array_prototype), key_constructor(), array_constructor,
           WRITABLE | CONFIGURABLE);
    install_array_intrinsics();
#define ARRAY_METHOD(owner, name, arity, entry, effects)
#define ARRAY_PROTOTYPE_ALIAS(symbol, target, watchpoint)                      \
  define(as_object(array_prototype), well_known_##symbol(),                    \
         (uintptr_t)&realm_array_intrinsics()[ARRAY_INTR_##target].method,     \
         WRITABLE | CONFIGURABLE | NATIVE_PROPERTY);                           \
  watch_property(as_object(array_prototype), well_known_##symbol(),            \
                 &watchpoint);
#define ARRAY_STATIC_GETTER(symbol, entry)                                     \
  builtin_getter(array_constructor, well_known_##symbol(), entry,              \
                 "get [Symbol." #symbol "]");
#include "tsllvm_intrinsics.def"
#undef ARRAY_STATIC_GETTER
#undef ARRAY_PROTOTYPE_ALIAS
#undef ARRAY_METHOD
  }
  return array_constructor;
}

static void install_arguments_iterator(tsobject *arguments) {
  tsllvm_rt_array_constructor();
  define(arguments, well_known_iterator(),
         (uintptr_t)&realm_array_intrinsics()[ARRAY_INTR_values].method,
         WRITABLE | CONFIGURABLE | NATIVE_PROPERTY);
}

tsv tsllvm_rt_array_new(void) {
  tsllvm_rt_array_constructor();
  return fresh_array(0);
}

tsv tsllvm_rt_array_append(tsv value, tsv element) {
  tsarray *array = (tsarray *)as_object(value);
  if (array->length == UINT32_MAX)
    return invalid_array_length();
  element_define(array, NULL, array->length, element);
  return value;
}

tsv tsllvm_rt_array_elide(tsv value) {
  tsarray *array = (tsarray *)as_object(value);
  if (array->length == UINT32_MAX)
    return invalid_array_length();
  array->length++;
  return value;
}
