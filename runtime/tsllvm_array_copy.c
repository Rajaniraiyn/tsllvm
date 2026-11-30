// Included after the Array indexed operations.

static tsv array_copy_within(tsv self, tsv receiver, const tsv *args,
                             uint64_t n,
                             tsv new_target __attribute__((unused))) {
  (void)self;
  if (!is_object(receiver))
    receiver = box_primitive(receiver);
  uint64_t length, to, from;
  if (receiver == TSV_EXCEPTION || !array_length_of(receiver, &length, NULL) ||
      !array_position(array_argument(args, n, 0), length, &to) ||
      !array_position(array_argument(args, n, 1), length, &from))
    return TSV_EXCEPTION;
  uint64_t end = length;
  tsv limit = array_argument(args, n, 2);
  if (limit != TSV_UNDEFINED && !array_position(limit, length, &end))
    return TSV_EXCEPTION;
  if (from >= end)
    return receiver;

  uint64_t count = end - from;
  if (count > length - to)
    count = length - to;
  bool backward = from < to && to < from + count;
  for (uint64_t i = 0; i < count; i++) {
    uint64_t offset = backward ? count - i - 1 : i;
    if (!indexed_move(receiver, from + offset, to + offset))
      return TSV_EXCEPTION;
  }
  return receiver;
}

static bool copy_array_element(tsv target, uint64_t to, tsv source,
                               uint64_t from) {
  tsv value = indexed_get(source, from, false);
  return value != TSV_EXCEPTION && create_element(target, to, value);
}

static tsv array_to_reversed(tsv self, tsv receiver, const tsv *args,
                             uint64_t n,
                             tsv new_target __attribute__((unused))) {
  (void)self;
  (void)args;
  (void)n;
  receiver = array_copy_receiver(receiver);
  uint64_t length;
  if (receiver == TSV_EXCEPTION || !array_length_of(receiver, &length, NULL))
    return TSV_EXCEPTION;
  tsv result = fresh_array(length);
  if (result == TSV_EXCEPTION)
    return result;
  for (uint64_t i = 0; i < length; i++)
    if (!copy_array_element(result, i, receiver, length - i - 1))
      return TSV_EXCEPTION;
  return result;
}

static tsv array_to_sorted(tsv self, tsv receiver, const tsv *args, uint64_t n,
                           tsv new_target __attribute__((unused))) {
  (void)self;
  return array_sort_mode(receiver, array_argument(args, n, 0), true);
}

static tsv array_to_spliced(tsv self, tsv receiver, const tsv *args, uint64_t n,
                            tsv new_target __attribute__((unused))) {
  (void)self;
  receiver = array_copy_receiver(receiver);
  uint64_t length, start, removed;
  if (receiver == TSV_EXCEPTION ||
      !array_splice_range(receiver, args, n, &length, &start, &removed))
    return TSV_EXCEPTION;
  uint64_t inserted = n > 2 ? n - 2 : 0;
  if (inserted > MAX_SAFE_LENGTH - (length - removed)) {
    type_error("Invalid array length");
    return TSV_EXCEPTION;
  }
  tsv result = fresh_array(length - removed + inserted);
  if (result == TSV_EXCEPTION)
    return result;
  for (uint64_t i = 0; i < start; i++)
    if (!copy_array_element(result, i, receiver, i))
      return TSV_EXCEPTION;
  for (uint64_t i = 0; i < inserted; i++)
    create_element(result, start + i, args[i + 2]);
  for (uint64_t i = start + removed; i < length; i++)
    if (!copy_array_element(result, i - removed + inserted, receiver, i))
      return TSV_EXCEPTION;
  return result;
}

static tsv array_invalid_replacement_index(tsv value) {
  tsstr *message =
      str_concat(ascii("Invalid index : "), diagnostic_value(value));
  if (message)
    return throw_boxed_error(RANGE_ERROR, from_str(message));
  return TSV_EXCEPTION;
}

static tsv array_with(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      tsv new_target __attribute__((unused))) {
  (void)self;
  receiver = array_copy_receiver(receiver);
  tsv index = array_argument(args, n, 0);
  uint64_t length;
  double relative;
  if (receiver == TSV_EXCEPTION || !array_length_of(receiver, &length, NULL) ||
      !numeric_value(index, &relative))
    return TSV_EXCEPTION;
  relative = integer_or_zero(relative);
  double actual = relative < 0 ? (double)length + relative : relative;
  if (actual < 0 || actual >= (double)length)
    return array_invalid_replacement_index(index);
  tsv result = fresh_array(length);
  if (result == TSV_EXCEPTION)
    return result;
  uint64_t changed = (uint64_t)actual;
  for (uint64_t i = 0; i < length; i++) {
    if (i == changed)
      create_element(result, i, array_argument(args, n, 1));
    else if (!copy_array_element(result, i, receiver, i))
      return TSV_EXCEPTION;
  }
  return result;
}
