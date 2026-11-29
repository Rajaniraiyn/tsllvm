// Included by tsllvm_binary.c after native storage and construction.
static tsv typed_array_species(tsv receiver, const tsv *args, uint64_t n,
                               uint64_t minimum, const char *method) {
  tsview *view = (tsview *)as_object(receiver);
  tsv ctor = binary_species(receiver, binary_array_constructors[view->type]);
  if (ctor == TSV_EXCEPTION)
    return ctor;
  tsv result = construct(ctor, ctor, args, n);
  if (result == TSV_EXCEPTION)
    return result;
  uint64_t length;
  if (!typed_array_validate(result, &length, method) ||
      !binary_same_content(view->type, ((tsview *)as_object(result))->type))
    return TSV_EXCEPTION;
  if (length < minimum)
    return binary_type_error(
        "Derived TypedArray constructor created an array which was too small");
  return result;
}

static bool typed_array_span(const tsv *args, uint64_t n, uint64_t length,
                             uint64_t *start, uint64_t *count) {
  uint64_t end = length;
  if (!array_position(array_argument(args, n, 0), length, start) ||
      (array_argument(args, n, 1) != TSV_UNDEFINED &&
       !array_position(args[1], length, &end)))
    return false;
  *count = end > *start ? end - *start : 0;
  return true;
}

BINARY_NATIVE(ta_subarray) {
  if (!binary_brand(receiver, TSV_HEAP_TYPED_ARRAY))
    return binary_type_error("this is not a typed array.");
  tsview *view = (tsview *)as_object(receiver);
  uint64_t length = typed_array_length(view), start, count;
  if (!typed_array_span(args, n, length, &start, &count))
    return TSV_EXCEPTION;
  bool tracking =
      view->length == UINT64_MAX && array_argument(args, n, 1) == TSV_UNDEFINED;
  tsv parameters[] = {
      view->buffer,
      from_d((double)(view->offset + start * binary_element_size(view->type))),
      from_d((double)count)};
  return typed_array_species(receiver, parameters, tracking ? 2 : 3, 0,
                             "subarray");
}

BINARY_NATIVE(ta_slice) {
  uint64_t length, start, count;
  if (!typed_array_validate(receiver, &length, "slice") ||
      !typed_array_span(args, n, length, &start, &count))
    return TSV_EXCEPTION;
  tsv size = from_d((double)count);
  tsv target = typed_array_species(receiver, &size, 1, count, "slice");
  if (target == TSV_EXCEPTION || !count)
    return target;
  if (!typed_array_validate(receiver, &length, "slice"))
    return TSV_EXCEPTION;
  if (start >= length)
    return target;
  if (count > length - start)
    count = length - start;
  tsview *from = (tsview *)as_object(receiver);
  tsview *to = (tsview *)as_object(target);
  if (from->type == to->type) {
    unsigned size = binary_element_size(from->type);
    // Species may return an alias. Slice copies forward in that case.
    for (uint64_t i = 0; i < count; i++)
      memmove(typed_array_address(to, i), typed_array_address(from, start + i),
              size);
  } else {
    for (uint64_t i = 0; i < count; i++)
      typed_array_store(to, i, typed_array_read(from, start + i));
  }
  return target;
}

BINARY_NATIVE(ta_set) {
  if (!binary_brand(receiver, TSV_HEAP_TYPED_ARRAY))
    return binary_type_error("this is not a typed array.");
  double offset;
  if (!numeric_value(array_argument(args, n, 1), &offset))
    return TSV_EXCEPTION;
  offset = isnan(offset) ? 0 : trunc(offset);
  const char *range = "offset is out of bounds";
  if (offset < 0)
    return binary_range_error(range);
  uint64_t length, count;
  if (!typed_array_validate(receiver, &length, "set"))
    return TSV_EXCEPTION;
  tsview *target = (tsview *)as_object(receiver);
  tsv source = array_argument(args, n, 0);
  if (binary_brand(source, TSV_HEAP_TYPED_ARRAY)) {
    if (!typed_array_validate(source, &count, "set"))
      return TSV_EXCEPTION;
    if (offset > (double)length || count > length - (uint64_t)offset)
      return binary_range_error(range);
    tsview *from = (tsview *)as_object(source);
    if (!binary_same_content(target->type, from->type))
      return TSV_EXCEPTION;
    if (!count)
      return TSV_UNDEFINED;
    if (from->type == target->type) {
      memmove(typed_array_address(target, (uint64_t)offset),
              typed_array_address(from, 0),
              count * binary_element_size(from->type));
    } else if (from->buffer == target->buffer) {
      tsv *values = xrealloc(NULL, count * sizeof *values);
      for (uint64_t i = 0; i < count; i++)
        values[i] = typed_array_read(from, i);
      for (uint64_t i = 0; i < count; i++)
        typed_array_store(target, (uint64_t)offset + i, values[i]);
      free(values);
    } else {
      for (uint64_t i = 0; i < count; i++)
        typed_array_store(target, (uint64_t)offset + i,
                          typed_array_read(from, i));
    }
    return TSV_UNDEFINED;
  }
  if (!array_length_of(source, &count, NULL))
    return TSV_EXCEPTION;
  if (offset > (double)length || count > length - (uint64_t)offset)
    return binary_range_error(range);
  for (uint64_t i = 0; i < count; i++)
    if (!typed_array_write(target, offset + (double)i,
                           indexed_get(source, i, false)))
      return TSV_EXCEPTION;
  return TSV_UNDEFINED;
}

BINARY_NATIVE(ta_at) {
  uint64_t length;
  double index;
  if (!typed_array_validate(receiver, &length, "at") ||
      !numeric_value(array_argument(args, n, 0), &index))
    return TSV_EXCEPTION;
  index = isnan(index) ? 0 : trunc(index);
  if (index < 0)
    index += length;
  if (index < 0 || index >= (double)length)
    return TSV_UNDEFINED;
  return typed_array_get((tsview *)as_object(receiver), (uint64_t)index);
}

BINARY_NATIVE(ta_fill) {
  uint64_t length, start, count;
  if (!typed_array_validate(receiver, &length, "fill"))
    return TSV_EXCEPTION;
  tsview *view = (tsview *)as_object(receiver);
  tsv value = binary_convert(view->type, array_argument(args, n, 0));
  if (value == TSV_EXCEPTION ||
      !typed_array_span(n ? args + 1 : args, n ? n - 1 : 0, length, &start,
                        &count) ||
      !typed_array_validate(receiver, &length, "fill"))
    return TSV_EXCEPTION;
  uint64_t end = start + count;
  if (end > length)
    end = length;
  for (uint64_t i = start; i < end; i++)
    typed_array_store(view, i, value);
  return receiver;
}

BINARY_NATIVE(ta_copy_within) {
  uint64_t length, target, start, count;
  if (!typed_array_validate(receiver, &length, "copyWithin") ||
      !array_position(array_argument(args, n, 0), length, &target) ||
      !typed_array_span(n ? args + 1 : args, n ? n - 1 : 0, length, &start,
                        &count))
    return TSV_EXCEPTION;
  if (count > length - target)
    count = length - target;
  if (!count)
    return receiver;
  if (!typed_array_validate(receiver, &length, "copyWithin"))
    return TSV_EXCEPTION;
  if (start >= length || target >= length)
    return receiver;
  if (count > length - target)
    count = length - target;
  if (count > length - start)
    count = length - start;
  tsview *view = (tsview *)as_object(receiver);
  memmove(typed_array_address(view, target), typed_array_address(view, start),
          count * binary_element_size(view->type));
  return receiver;
}

static tsv typed_array_reverse(tsv receiver, bool copy) {
  uint64_t length;
  if (!typed_array_validate(receiver, &length, copy ? "toReversed" : "reverse"))
    return TSV_EXCEPTION;
  tsview *view = (tsview *)as_object(receiver);
  unsigned size = binary_element_size(view->type);
  if (copy) {
    tsv result = typed_array_allocate(binary_array_prototypes[view->type],
                                      view->type, length);
    if (result == TSV_EXCEPTION)
      return result;
    tsview *out = (tsview *)as_object(result);
    for (uint64_t i = 0; i < length; i++)
      memcpy(typed_array_address(out, i),
             typed_array_address(view, length - i - 1), size);
    return result;
  }
  for (uint64_t i = 0; i < length / 2; i++) {
    uint64_t temporary;
    uint8_t *first = typed_array_address(view, i);
    uint8_t *last = typed_array_address(view, length - i - 1);
    memcpy(&temporary, first, size);
    memcpy(first, last, size);
    memcpy(last, &temporary, size);
  }
  return receiver;
}

BINARY_NATIVE(ta_reverse) { return typed_array_reverse(receiver, false); }
BINARY_NATIVE(ta_to_reversed) { return typed_array_reverse(receiver, true); }

BINARY_NATIVE(ta_with) {
  uint64_t length;
  double index;
  if (!typed_array_validate(receiver, &length, "with") ||
      !numeric_value(array_argument(args, n, 0), &index))
    return TSV_EXCEPTION;
  index = isnan(index) ? 0 : trunc(index);
  if (index < 0)
    index += (double)length;
  tsview *view = (tsview *)as_object(receiver);
  tsv value = binary_convert(view->type, array_argument(args, n, 1));
  if (value == TSV_EXCEPTION)
    return value;
  if (!binary_valid_index(view, index + 0.0))
    return binary_range_error("Invalid typed array index");
  tsv result = typed_array_allocate(binary_array_prototypes[view->type],
                                    view->type, length);
  if (result == TSV_EXCEPTION)
    return result;
  tsview *out = (tsview *)as_object(result);
  uint64_t available = typed_array_length(view);
  unsigned size = binary_element_size(view->type);
  for (uint64_t i = 0; i < length; i++) {
    if ((double)i == index) {
      typed_array_store(out, i, value);
    } else if (i < available) {
      memcpy(typed_array_address(out, i), typed_array_address(view, i), size);
    } else if (!typed_array_write(out, (double)i, TSV_UNDEFINED)) {
      return TSV_EXCEPTION;
    }
  }
  return result;
}

typedef enum { TA_INCLUDES, TA_INDEX_OF, TA_LAST_INDEX_OF } tasearch;

static tsv typed_array_search(tsv receiver, const tsv *args, uint64_t n,
                              tasearch mode, const char *name) {
  uint64_t length;
  if (!typed_array_validate(receiver, &length, name))
    return TSV_EXCEPTION;
  tsv absent = mode == TA_INCLUDES ? TSV_FALSE : from_d(-1);
  if (!length)
    return absent;
  double position = mode == TA_LAST_INDEX_OF && n < 2 ? (double)length - 1 : 0;
  if (n >= 2 && !numeric_value(args[1], &position))
    return TSV_EXCEPTION;
  position = isnan(position) ? 0 : trunc(position);
  if (position < 0)
    position += (double)length;
  int64_t step = mode == TA_LAST_INDEX_OF ? -1 : 1;
  if (step < 0) {
    if (position < 0)
      return absent;
    position = fmin(position, (double)length - 1);
  } else {
    if (position >= (double)length)
      return absent;
    position = fmax(0, position);
  }
  tsv sought = array_argument(args, n, 0);
  tsview *view = (tsview *)as_object(receiver);
  for (int64_t i = (int64_t)position; i >= 0 && (uint64_t)i < length;
       i += step) {
    tsv value = typed_array_get(view, (uint64_t)i);
    if (mode == TA_INCLUDES) {
      if (strict_eq(sought, value) ||
          (is_num(sought) && is_num(value) && isnan(to_d(sought)) &&
           isnan(to_d(value))))
        return TSV_TRUE;
    } else if (value != TSV_UNDEFINED && strict_eq(sought, value)) {
      return from_d((double)i);
    }
  }
  return absent;
}

BINARY_NATIVE(ta_includes) {
  return typed_array_search(receiver, args, n, TA_INCLUDES, "includes");
}
BINARY_NATIVE(ta_index_of) {
  return typed_array_search(receiver, args, n, TA_INDEX_OF, "indexOf");
}
BINARY_NATIVE(ta_last_index_of) {
  return typed_array_search(receiver, args, n, TA_LAST_INDEX_OF, "lastIndexOf");
}

BINARY_NATIVE(ta_join) {
  uint64_t length;
  if (!typed_array_validate(receiver, &length, "join"))
    return TSV_EXCEPTION;
  tsv separator = array_argument(args, n, 0);
  tsstr *sep = separator == TSV_UNDEFINED ? ascii(",") : to_string(separator);
  if (!sep)
    return TSV_EXCEPTION;
  tsview *view = (tsview *)as_object(receiver);
  uint16_t *buffer = NULL;
  size_t used = 0, capacity = 0;
  tsv result = TSV_EXCEPTION;
  for (uint64_t i = 0; i < length; i++) {
    if (i && !append_join_part(&buffer, &used, &capacity, sep))
      goto done;
    tsv value = typed_array_get(view, i);
    if (value != TSV_UNDEFINED) {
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
  return result;
}

typedef enum {
  TA_MAP,
  TA_FILTER,
  TA_EVERY,
  TA_SOME,
  TA_FOR_EACH,
  TA_FIND,
  TA_FIND_INDEX,
  TA_FIND_LAST,
  TA_FIND_LAST_INDEX,
  TA_REDUCE,
  TA_REDUCE_RIGHT,
} tacallback;

static tsv typed_array_callback(tsv receiver, const tsv *args, uint64_t n,
                                tacallback mode, const char *name) {
  uint64_t length;
  if (!typed_array_validate(receiver, &length, name))
    return TSV_EXCEPTION;
  tsv callback = array_argument(args, n, 0);
  if (!is_function(callback)) {
    array_callback_error(callback);
    return TSV_EXCEPTION;
  }
  bool reduce = mode == TA_REDUCE || mode == TA_REDUCE_RIGHT;
  bool reverse = mode == TA_REDUCE_RIGHT || mode == TA_FIND_LAST ||
                 mode == TA_FIND_LAST_INDEX;
  tsv this_arg = reduce ? TSV_UNDEFINED : array_argument(args, n, 1);
  tsv result = TSV_UNDEFINED;
  tsv list = TSV_UNDEFINED;
  uint64_t used = 0;
  if (mode == TA_MAP) {
    tsv size = from_d((double)length);
    result = typed_array_species(receiver, &size, 1, length, name);
    if (result == TSV_EXCEPTION)
      return result;
  } else if (mode == TA_FILTER) {
    list = fresh_array(0);
  } else if (reduce) {
    if (!length && n < 2)
      return binary_type_error("Reduce of empty array with no initial value");
    result = array_argument(args, n, 1);
  }
  tsview *view = (tsview *)as_object(receiver);
  for (uint64_t k = 0; k < length; k++) {
    uint64_t index = reverse ? length - 1 - k : k;
    tsv element = typed_array_get(view, index);
    if (reduce && !k && n < 2) {
      result = element;
      continue;
    }
    tsv parameters[] = {result, element, from_d((double)index), receiver};
    tsv value = as_function(callback)->code(
        callback, this_arg, reduce ? parameters : parameters + 1,
        reduce ? 4 : 3, TSV_UNDEFINED);
    if (value == TSV_EXCEPTION)
      return value;
    bool selected = truthy(value);
    switch (mode) {
    case TA_MAP:
      if (!typed_array_write((tsview *)as_object(result), (double)index, value))
        return TSV_EXCEPTION;
      break;
    case TA_FILTER:
      if (selected) {
        if (tsllvm_rt_array_append(list, element) == TSV_EXCEPTION)
          return TSV_EXCEPTION;
        used++;
      }
      break;
    case TA_EVERY:
      if (!selected)
        return TSV_FALSE;
      break;
    case TA_SOME:
      if (selected)
        return TSV_TRUE;
      break;
    case TA_FIND:
    case TA_FIND_LAST:
      if (selected)
        return element;
      break;
    case TA_FIND_INDEX:
    case TA_FIND_LAST_INDEX:
      if (selected)
        return from_d((double)index);
      break;
    case TA_REDUCE:
    case TA_REDUCE_RIGHT:
      result = value;
      break;
    case TA_FOR_EACH:
      break;
    }
  }
  switch (mode) {
  case TA_EVERY:
    return TSV_TRUE;
  case TA_SOME:
    return TSV_FALSE;
  case TA_FIND_INDEX:
  case TA_FIND_LAST_INDEX:
    return from_d(-1);
  case TA_FILTER: {
    tsv size = from_d((double)used);
    result = typed_array_species(receiver, &size, 1, used, name);
    if (result == TSV_EXCEPTION)
      return result;
    for (uint64_t i = 0; i < used; i++)
      if (!typed_array_write((tsview *)as_object(result), (double)i,
                             indexed_get(list, i, false)))
        return TSV_EXCEPTION;
    return result;
  }
  default:
    return result;
  }
}

#define TA_CALLBACK(entry, mode, method)                                       \
  BINARY_NATIVE(entry) {                                                       \
    return typed_array_callback(receiver, args, n, mode, #method);             \
  }
TA_CALLBACK(ta_map, TA_MAP, map)
TA_CALLBACK(ta_filter, TA_FILTER, filter)
TA_CALLBACK(ta_every, TA_EVERY, every)
TA_CALLBACK(ta_some, TA_SOME, some)
TA_CALLBACK(ta_for_each, TA_FOR_EACH, forEach)
TA_CALLBACK(ta_find, TA_FIND, find)
TA_CALLBACK(ta_find_index, TA_FIND_INDEX, findIndex)
TA_CALLBACK(ta_find_last, TA_FIND_LAST, findLast)
TA_CALLBACK(ta_find_last_index, TA_FIND_LAST_INDEX, findLastIndex)
TA_CALLBACK(ta_reduce, TA_REDUCE, reduce)
TA_CALLBACK(ta_reduce_right, TA_REDUCE_RIGHT, reduceRight)
#undef TA_CALLBACK

static bool typed_sort_left(uint64_t a, uint64_t b, tselement_type type,
                            tsv compare, bool *left) {
  tsv x = binary_decode(type, a), y = binary_decode(type, b);
  if (compare != TSV_UNDEFINED) {
    tsv args[] = {x, y};
    tsv result = as_function(compare)->code(compare, TSV_UNDEFINED, args, 2,
                                            TSV_UNDEFINED);
    double order;
    if (!numeric_value(result, &order))
      return false;
    *left = !(order > 0);
  } else if (binary_bigint_type(type)) {
    *left = bigint_compare(x, y) <= 0;
  } else {
    double first = to_d(x), second = to_d(y);
    *left =
        isnan(second) || first < second ||
        (first == second && (first != 0 || signbit(first) || !signbit(second)));
  }
  return true;
}

static bool typed_merge_sort(uint64_t *source, uint64_t *target, uint64_t start,
                             uint64_t end, tselement_type type, tsv compare) {
  if (end - start < 2)
    return true;
  uint64_t middle = start + (end - start) / 2;
  if (!typed_merge_sort(target, source, start, middle, type, compare) ||
      !typed_merge_sort(target, source, middle, end, type, compare))
    return false;
  uint64_t left = start, right = middle;
  for (uint64_t i = start; i < end; i++) {
    bool take_left = right == end;
    if (left < middle && right < end &&
        !typed_sort_left(source[left], source[right], type, compare,
                         &take_left))
      return false;
    target[i] = take_left ? source[left++] : source[right++];
  }
  return true;
}

static uint64_t typed_sort_writeback(tselement_type type, uint64_t bits) {
  // Comparator sorting publishes Number values through the element format.
  // Float16 canonicalizes the payload and Float32 quiets signaling NaNs.
  if (type == BIN_FLOAT16 && (bits & 0x7fff) > 0x7c00)
    return (bits & 0x8000) | 0x7e00;
  if (type == BIN_FLOAT32 && (bits & 0x7fffffff) > 0x7f800000)
    return bits | 0x00400000;
  return bits;
}

static tsv typed_array_sort(tsv receiver, tsv compare, bool copy) {
  if (compare != TSV_UNDEFINED && !is_function(compare))
    return PROPERTY_ERROR(
        ascii(
            "The comparison function must be either a function or undefined: "),
        diagnostic_value(compare));
  uint64_t length;
  if (!typed_array_validate(receiver, &length, copy ? "toSorted" : "sort"))
    return TSV_EXCEPTION;
  tsview *view = (tsview *)as_object(receiver);
  tsv result = copy ? typed_array_allocate(binary_array_prototypes[view->type],
                                           view->type, length)
                    : receiver;
  if (result == TSV_EXCEPTION || !length || (!copy && length == 1))
    return result;
  tsview *out = (tsview *)as_object(result);
  unsigned size = binary_element_size(view->type);
  uint64_t *source = xrealloc(NULL, length * sizeof *source);
  uint64_t *target = xrealloc(NULL, length * sizeof *target);
  for (uint64_t i = 0; i < length; i++) {
    uint64_t bits =
        binary_load(typed_array_address(view, i), size, NATIVE_LITTLE_ENDIAN);
    source[i] = target[i] = bits;
  }
  bool roundtrip = compare != TSV_UNDEFINED && length > 1;
  bool ok = typed_merge_sort(source, target, 0, length, view->type, compare);
  if (ok) {
    uint64_t available = typed_array_length(out);
    if (length > available)
      length = available;
    for (uint64_t i = 0; i < length; i++) {
      uint64_t bits = target[i];
      if (roundtrip)
        bits = typed_sort_writeback(out->type, bits);
      binary_store(typed_array_address(out, i), size, NATIVE_LITTLE_ENDIAN,
                   bits);
    }
  }
  free(target);
  free(source);
  return ok ? result : TSV_EXCEPTION;
}

BINARY_NATIVE(ta_sort) {
  return typed_array_sort(receiver, array_argument(args, n, 0), false);
}
BINARY_NATIVE(ta_to_sorted) {
  return typed_array_sort(receiver, array_argument(args, n, 0), true);
}

BINARY_NATIVE(ta_abstract_call) {
  return binary_type_error(
      "Abstract class TypedArray not directly constructable");
}

static tsv typed_array_create(tsv ctor, uint64_t length, const char *name) {
  if (!is_constructor(ctor))
    return PROPERTY_ERROR(diagnostic_value(ctor),
                          ascii(" is not a constructor"));
  tsv size = from_d((double)length);
  tsv result = construct(ctor, ctor, &size, 1);
  if (result == TSV_EXCEPTION)
    return result;
  uint64_t capacity;
  if (!typed_array_validate(result, &capacity, name))
    return TSV_EXCEPTION;
  if (capacity < length)
    return binary_type_error(
        "Derived TypedArray constructor created an array which was too small");
  return result;
}

BINARY_NATIVE(ta_of) {
  tsv result = typed_array_create(receiver, n, "of");
  if (result == TSV_EXCEPTION)
    return result;
  for (uint64_t i = 0; i < n; i++)
    if (!typed_array_write((tsview *)as_object(result), (double)i, args[i]))
      return TSV_EXCEPTION;
  return result;
}

BINARY_NATIVE(ta_from) {
  if (!is_constructor(receiver))
    return PROPERTY_ERROR(diagnostic_value(receiver),
                          ascii(" is not a constructor"));
  tsv mapper = array_argument(args, n, 1);
  if (mapper != TSV_UNDEFINED && !is_function(mapper)) {
    array_callback_error(mapper);
    return TSV_EXCEPTION;
  }
  tsv source = array_argument(args, n, 0);
  if (nullish(source))
    return binary_type_error("undefined is not iterable (cannot read property "
                             "Symbol(Symbol.iterator))");
  tsv method = get_property(source, well_known_iterator());
  if (method == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  if (!nullish(method)) {
    if (!is_function(method))
      return binary_type_error("Found non-callable @@iterator");
    source = binary_collect(source, method);
    if (source == TSV_EXCEPTION)
      return source;
  }
  uint64_t length;
  if (!array_length_of(source, &length, NULL))
    return TSV_EXCEPTION;
  tsv result = typed_array_create(receiver, length, "from");
  if (result == TSV_EXCEPTION)
    return result;
  tsv this_arg = array_argument(args, n, 2);
  for (uint64_t i = 0; i < length; i++) {
    tsv value = indexed_get(source, i, false);
    if (value == TSV_EXCEPTION)
      return value;
    if (mapper != TSV_UNDEFINED) {
      tsv parameters[] = {value, from_d((double)i)};
      value = as_function(mapper)->code(mapper, this_arg, parameters, 2,
                                        TSV_UNDEFINED);
    }
    if (!typed_array_write((tsview *)as_object(result), (double)i, value))
      return TSV_EXCEPTION;
  }
  return result;
}
