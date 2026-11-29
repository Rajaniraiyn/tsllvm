// Included after the shared object dispatch. Native methods use the same
// [[Get]], [[Set]], [[HasProperty]] and [[Delete]] paths as compiled code.
#define MAX_SAFE_LENGTH UINT64_C(9007199254740991)

static bool strict_eq(tsv a, tsv b);

static void array_callback_error(tsv callback) {
  if (is_str(callback)) {
    PROPERTY_ERROR(ascii("string \""), as_str(callback),
                   ascii("\" is not a function"));
  } else if (is_num(callback) || callback == TSV_TRUE ||
             callback == TSV_FALSE || callback == TSV_NULL) {
    const char *type = is_num(callback)       ? "number "
                       : callback == TSV_NULL ? "object "
                                              : "boolean ";
    PROPERTY_ERROR(ascii(type), diagnostic_value(callback),
                   ascii(" is not a function"));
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
  double number;
  if (!numeric_value(raw, &number))
    return false;
  *length = number > 0 ? (uint64_t)fmin(number, MAX_SAFE_LENGTH) : 0;
  return true;
}

static bool array_position(tsv value, uint64_t length, uint64_t *index) {
  double number;
  if (!numeric_value(value, &number))
    return false;
  number = isnan(number) ? 0 : trunc(number);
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
  if (is_str(receiver) && index < as_str(receiver)->len) {
    tsstr *unit = str_alloc(1);
    unit->units[0] = as_str(receiver)->units[index];
    return from_str(unit);
  }
  tsstr *key = num_to_str((double)index);
  uint64_t slot;
  tsobject *holder = lookup(receiver, key, &slot);
  return holder         ? get_own(holder, slot, receiver)
         : skip_missing ? TSV_HOLE
                        : TSV_UNDEFINED;
}

static bool indexed_set(tsv receiver, uint64_t index, tsv value) {
  tsv key = from_str(num_to_str((double)index));
  return tsllvm_rt_object_set(receiver, key, value, 1) != TSV_EXCEPTION;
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
    uint64_t slot = own_slot(object, key);
    if (slot != MISSING_SLOT && !(slot_flags(object, slot) & CONFIGURABLE)) {
      PROPERTY_ERROR(ascii("Cannot redefine property: "), key);
      return false;
    }
    define(object, key, value, DATA_PROPERTY);
  }
  return true;
}

static tsv fresh_array(uint64_t length) {
  if (length > UINT32_MAX)
    return invalid_array_length();
  return array_new(array_prototype, (uint32_t)length);
}

static tsv species_array(tsv original, uint64_t length) {
  if (is_array(original)) {
    tsv constructor = get_property(original, key_constructor());
    if (constructor == TSV_EXCEPTION)
      return constructor;
    if (constructor != TSV_UNDEFINED && !is_object(constructor)) {
      type_error("object.constructor[Symbol.species] is not a constructor");
      return TSV_EXCEPTION;
    }
    // The inherited Array species getter returns its receiver. Programs
    // cannot create symbol properties until the shared Symbol support lands.
    for (tsv holder = constructor; is_object(holder);
         holder = as_object(holder)->properties.prototype) {
      if (holder != array_constructor)
        continue;
      if (!is_constructor(constructor)) {
        type_error("object.constructor[Symbol.species] is not a constructor");
        return TSV_EXCEPTION;
      }
      if (constructor != array_constructor) {
        tsv size = from_d((double)length);
        return construct(constructor, constructor, &size, 1);
      }
      break;
    }
  }
  return fresh_array(length);
}

static tsv array_call(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target) {
  (void)receiver;
  tsv prototype = array_prototype;
  if (new_target != TSV_UNDEFINED && new_target != self) {
    tsv candidate = get_property(new_target, key_prototype());
    if (candidate == TSV_EXCEPTION)
      return candidate;
    if (is_object(candidate))
      prototype = candidate;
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
  return from_bool(is_array(array_argument(args, n, 0)));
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

static bool has_array_iterator(tsv value) {
  for (tsv p = value; is_object(p); p = as_object(p)->properties.prototype)
    if (p == array_prototype)
      return true;
  return false;
}

static tsv string_iterator_next(tsstr *string, uint32_t *index) {
  uint32_t start = (*index)++;
  uint16_t lead = string->units[start];
  if (lead >= 0xd800 && lead <= 0xdbff && *index < string->len) {
    uint16_t trail = string->units[*index];
    if (trail >= 0xdc00 && trail <= 0xdfff)
      ++*index;
  }
  uint32_t size = *index - start;
  tsstr *part = str_alloc(size);
  memcpy(part->units, string->units + start, size * sizeof *part->units);
  return from_str(part);
}

static tsv array_from_close(tsv iterator) {
  tsv exception = tsllvm_rt_take_exception();
  tsv close = get_property(iterator, ascii("return"));
  if (is_function(close))
    as_function(close)->code(close, iterator, NULL, 0, TSV_UNDEFINED);
  tsllvm_rt_raise(exception);
  return TSV_EXCEPTION;
}

static tsv array_from_iterator(tsv receiver, tsv source, tsv method, tsv mapper,
                               tsv this_arg) {
  // Array.from allocates its result before calling the iterator method.
  tsv result = array_form_result(receiver, 0, true);
  if (result == TSV_EXCEPTION)
    return result;
  tsv iterator =
      as_function(method)->code(method, source, NULL, 0, TSV_UNDEFINED);
  if (iterator == TSV_EXCEPTION)
    return iterator;
  if (!is_object(iterator))
    return PROPERTY_ERROR(
        ascii("Result of the Symbol.iterator method is not an object"));
  tsv next = get_property(iterator, ascii("next"));
  if (next == TSV_EXCEPTION)
    return next;
  if (!is_function(next))
    return PROPERTY_ERROR(diagnostic_value(next), ascii(" is not a function"));
  for (uint64_t index = 0; index < MAX_SAFE_LENGTH; index++) {
    tsv entry = as_function(next)->code(next, iterator, NULL, 0, TSV_UNDEFINED);
    if (entry == TSV_EXCEPTION)
      return entry;
    if (!is_object(entry))
      return PROPERTY_ERROR(ascii("Iterator result "), diagnostic_value(entry),
                            ascii(" is not an object"));
    tsv done = get_property(entry, ascii("done"));
    if (done == TSV_EXCEPTION)
      return done;
    if (truthy(done))
      return put_length(result, index) ? result : TSV_EXCEPTION;
    tsv value = get_property(entry, ascii("value"));
    if (value == TSV_EXCEPTION)
      return value;
    if (mapper != TSV_UNDEFINED) {
      tsv inputs[] = {value, from_d(index)};
      value =
          as_function(mapper)->code(mapper, this_arg, inputs, 2, TSV_UNDEFINED);
      if (value == TSV_EXCEPTION)
        return array_from_close(iterator);
    }
    if (!create_element(result, index, value))
      return array_from_close(iterator);
  }
  type_error("Array.from iterator exceeded the maximum safe integer");
  return array_from_close(iterator);
}

static tsv array_from(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target __attribute__((unused))) {
  (void)self;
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
  uint64_t iterator_slot;
  tsv base = is_object(source) ? source : primitive_prototype(source);
  tsobject *holder = lookup(base, well_known_iterator(), &iterator_slot);
  if (holder) {
    tsv method = get_own(holder, iterator_slot, source);
    if (method == TSV_EXCEPTION)
      return method;
    if (!nullish(method)) {
      if (!is_function(method)) {
        type_error("Found non-callable @@iterator");
        return TSV_EXCEPTION;
      }
      return array_from_iterator(receiver, source, method, mapper, this_arg);
    }
  }
  bool string = !holder && is_str(source);
  bool iterable = !holder && (string || has_array_iterator(source));
  uint64_t length = 0;
  if (!iterable && !array_length_of(source, &length, "Array.from"))
    return TSV_EXCEPTION;
  tsv result = array_form_result(receiver, length, iterable);
  if (result == TSV_EXCEPTION)
    return result;
  uint32_t string_index = 0;
  uint64_t i = 0;
  for (;; i++) {
    if (iterable && !string &&
        !array_length_of(source, &length, "Array Iterator"))
      return TSV_EXCEPTION;
    if (string ? string_index >= as_str(source)->len : i >= length)
      break;
    tsv value = string ? string_iterator_next(as_str(source), &string_index)
                       : indexed_get(source, i, false);
    if (value == TSV_EXCEPTION)
      return value;
    if (mapper != TSV_UNDEFINED) {
      tsv inputs[] = {value, from_d((double)i)};
      value =
          as_function(mapper)->code(mapper, this_arg, inputs, 2, TSV_UNDEFINED);
      if (value == TSV_EXCEPTION)
        return value;
    }
    if (!create_element(result, i, value))
      return TSV_EXCEPTION;
  }
  return put_length(result, i) ? result : TSV_EXCEPTION;
}

static tsv array_push(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target __attribute__((unused))) {
  (void)self;
  uint64_t length;
  if (!array_length_of(receiver, &length, NULL))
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
  uint64_t length;
  if (!array_length_of(receiver, &length, NULL))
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
  uint64_t length;
  if (!array_length_of(receiver, &length, NULL))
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

static tsv array_splice(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        tsv new_target __attribute__((unused))) {
  (void)self;
  uint64_t length, start, removed = 0;
  if (!array_length_of(receiver, &length, NULL) ||
      !array_position(array_argument(args, n, 0), length, &start))
    return TSV_EXCEPTION;
  if (n == 1) {
    removed = length - start;
  } else if (n >= 2) {
    double raw;
    if (!numeric_value(args[1], &raw))
      return TSV_EXCEPTION;
    removed = (uint64_t)fmin(fmax(raw, 0), (double)(length - start));
  }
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
    if (is_array(value)) {
      uint64_t length = ((tsarray *)as_object(value))->length;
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

static bool append_join_part(uint16_t **buffer, size_t *used, size_t *capacity,
                             tsstr *part) {
  size_t next = *used + part->len;
  if (next > (1u << 29) - 24) {
    tsllvm_rt_throw_error("RangeError", 10, "Invalid string length", 21);
    return false;
  }
  if (!part->len)
    return true;
  if (next > *capacity) {
    *capacity = fmax(next, *capacity * 2 + 16);
    *buffer = xrealloc(*buffer, *capacity * sizeof **buffer);
  }
  memcpy(*buffer + *used, part->units, part->len * sizeof **buffer);
  *used = next;
  return true;
}

static tsv array_join(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target __attribute__((unused))) {
  (void)self;
  uint64_t length;
  if (!array_length_of(receiver, &length, NULL))
    return TSV_EXCEPTION;
  tsv delimiter = array_argument(args, n, 0);
  tsstr *separator =
      delimiter == TSV_UNDEFINED ? ascii(",") : to_string(delimiter);
  if (!separator)
    return TSV_EXCEPTION;
  for (tsjoin_frame *frame = active_join; frame; frame = frame->parent)
    if (frame->receiver == receiver)
      return from_str(empty_string());
  tsjoin_frame frame = {active_join, receiver};
  active_join = &frame;
  tsv result = TSV_EXCEPTION;
  uint16_t *buffer = NULL;
  size_t used = 0, capacity = 0;
  for (uint64_t i = 0; i < length; i++) {
    if (i && !append_join_part(&buffer, &used, &capacity, separator))
      goto done;
    tsv value = indexed_get(receiver, i, false);
    if (value == TSV_EXCEPTION)
      goto done;
    if (!nullish(value)) {
      tsstr *part = to_string(value);
      if (!part || !append_join_part(&buffer, &used, &capacity, part))
        goto done;
    }
  }
  tsstr *text = str_alloc((uint32_t)used);
  if (used)
    memcpy(text->units, buffer, used * sizeof *buffer);
  result = from_str(text);
done:
  free(buffer);
  active_join = frame.parent;
  return result;
}

static tsv array_tostring(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          tsv new_target __attribute__((unused))) {
  if (nullish(receiver)) {
    type_error("Cannot convert undefined or null to object");
    return TSV_EXCEPTION;
  }
  tsv join = get_property(receiver, ascii("join"));
  if (join == TSV_EXCEPTION)
    return join;
  if (is_function(join))
    return as_function(join)->code(join, receiver, NULL, 0, TSV_UNDEFINED);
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
    position = isnan(position) ? 0 : trunc(position);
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
  uint64_t length;
  if (!array_length_of(receiver, &length, NULL))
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
  uint64_t length, start, end;
  if (!array_length_of(receiver, &length, NULL) ||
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
  index = isnan(index) ? 0 : trunc(index);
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

static tsv array_visit(tsv receiver, const tsv *args, uint64_t n,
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
    tscode entry = as_function(callback)->code;
    tsv index = from_d((double)i);
    if (reduce) {
      if (initialized) {
        tsv inputs[] = {accumulator, value, index, receiver};
        accumulator = entry(callback, TSV_UNDEFINED, inputs, 4, TSV_UNDEFINED);
        if (accumulator == TSV_EXCEPTION)
          return accumulator;
      } else {
        accumulator = value;
        initialized = true;
      }
      continue;
    }
    tsv inputs[] = {value, index, receiver};
    tsv mapped = entry(callback, second, inputs, 3, TSV_UNDEFINED);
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
    case VISIT_FLAT_MAP:
      if (is_array(mapped)) {
        if (!flatten_into(target, &out, mapped,
                          ((tsarray *)as_object(mapped))->length, 0, 0))
          return TSV_EXCEPTION;
      } else if (!create_element(target, out++, mapped)) {
        return TSV_EXCEPTION;
      }
      break;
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
    tsllvm_rt_throw_error("RangeError", 10, "Maximum call stack size exceeded",
                          32);
    return false;
  }
  for (uint64_t i = 0; i < length; i++) {
    tsv value = indexed_get(source, i, true);
    if (value == TSV_EXCEPTION)
      return false;
    if (value == TSV_HOLE)
      continue;
    if (depth > 0 && is_array(value)) {
      if (!flatten_into(target, out, value,
                        ((tsarray *)as_object(value))->length, depth - 1,
                        nesting + 1))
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

static tsv array_sort(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target __attribute__((unused))) {
  (void)self;
  tsv compare = array_argument(args, n, 0);
  if (compare != TSV_UNDEFINED && !is_function(compare)) {
    PROPERTY_ERROR(
        ascii(
            "The comparison function must be either a function or undefined: "),
        diagnostic_value(compare));
    return TSV_EXCEPTION;
  }
  uint64_t length;
  if (!array_length_of(receiver, &length, NULL))
    return TSV_EXCEPTION;
  tsv *values = NULL;
  size_t count = 0, capacity = 0;
  uint64_t undef = 0;
  tsv result = TSV_EXCEPTION;
  for (uint64_t i = 0; i < length; i++) {
    tsv value = indexed_get(receiver, i, true);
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

typedef struct {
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

static tsarray_intrinsic array_intrinsics[] = {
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

static void install_array_intrinsics(void) {
  for (unsigned i = 0; i < ARRAY_INTR_COUNT; i++) {
    tsarray_intrinsic *method = &array_intrinsics[i];
    tsv holder = method->on_prototype ? array_prototype : array_constructor;
    tsstr *key = ascii(method->method.name);
    define(as_object(holder), key, (uintptr_t)&method->method,
           WRITABLE | CONFIGURABLE | NATIVE_PROPERTY);
    watch_property(as_object(holder), key, &method->lookup);
  }
}

tsv tsllvm_rt_array_method(tsv receiver, tsv key, uint64_t id,
                           uint64_t *cache) {
  if (id < ARRAY_INTR_COUNT && is_object(receiver)) {
    tsarray_intrinsic *method = &array_intrinsics[id];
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
      callee == array_intrinsics[id].method.value)
    return tsllvm_rt_array_direct(receiver, args, n, id);
  return tsllvm_rt_invoke(callee, receiver, args, n, label, length);
}

tsv tsllvm_rt_array_constructor(void) {
  if (!array_constructor) {
    init_intrinsics();
    array_prototype = array_new(object_prototype, 0);
    array_constructor = native(array_call, "Array", 1);
    init_function(array_constructor);
    define(as_object(array_constructor), key_prototype(), array_prototype, 0);
    define(as_object(array_prototype), key_constructor(), array_constructor,
           WRITABLE | CONFIGURABLE);
    install_array_intrinsics();
  }
  return array_constructor;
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

tsv tsllvm_rt_array_spread(tsv target, tsv source, const char *message,
                           int64_t message_length) {
  if (is_str(source)) {
    tsstr *string = as_str(source);
    for (uint32_t i = 0; i < string->len;) {
      if (tsllvm_rt_array_append(target, string_iterator_next(string, &i)) ==
          TSV_EXCEPTION)
        return TSV_EXCEPTION;
    }
    return target;
  }
  if (!has_array_iterator(source)) {
    tsllvm_rt_throw_error("TypeError", 9, message, message_length);
    return TSV_EXCEPTION;
  }
  for (uint64_t i = 0;; i++) {
    uint64_t length;
    if (!array_length_of(source, &length, "Array Iterator"))
      return TSV_EXCEPTION;
    if (i >= length)
      return target;
    tsv element = indexed_get(source, i, false);
    if (element == TSV_EXCEPTION ||
        tsllvm_rt_array_append(target, element) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
}
