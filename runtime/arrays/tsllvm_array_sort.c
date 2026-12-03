static RT_COLD tsv sort_comparator_error(tsv compare) {
  return PROPERTY_ERROR(
      ascii("The comparison function must be either a function or undefined: "),
      diagnostic_value(compare));
}

static bool sort_compare_callback(tsv compare, tsv left, tsv right,
                                  double *order) {
  tsv args[] = {left, right};
  tsv value = enter_callable(compare, TSV_UNDEFINED, args, 2, TSV_UNDEFINED);
  return numeric_value(value, order);
}

static bool sort_compare(tsv left, tsv right, tsv compare, double *order) {
  if (compare != TSV_UNDEFINED)
    return sort_compare_callback(compare, left, right, order);
  tsstr *a = to_string(left);
  if (!a)
    return false;
  tsstr *b = to_string(right);
  if (!b)
    return false;
  *order = str_cmp(a, b);
  return true;
}

// Node 26's observable comparison order follows TimSort. The receiver is
// collected before calling this sorter and is only written back on success.
typedef struct {
  tsv compare;
  tsv *scratch;
  size_t scratch_size;
  unsigned gallop_threshold;
} tssort;

typedef struct {
  size_t start, count;
} tssort_run;

static bool sort_less(tssort *sort, tsv a, tsv b, bool *less) {
  double order;
  if (!sort_compare(a, b, sort->compare, &order))
    return false;
  *less = order < 0;
  return true;
}

static bool insert_sort(tssort *sort, tsv *values, size_t next, size_t end) {
  for (; next < end; next++) {
    tsv value = values[next];
    size_t low = 0, high = next;
    while (low < high) {
      size_t middle = low + (high - low) / 2;
      bool less;
      if (!sort_less(sort, value, values[middle], &less))
        return false;
      if (less)
        high = middle;
      else
        low = middle + 1;
    }
    memmove(values + low + 1, values + low, (next - low) * sizeof *values);
    values[low] = value;
  }
  return true;
}

static bool sort_run(tssort *sort, tsv *values, size_t available,
                     size_t minimum, size_t *length) {
  size_t count = 1;
  bool descending = false;
  if (available >= 2) {
    if (!sort_less(sort, values[1], values[0], &descending))
      return false;
    for (count = 2; count < available; count++) {
      bool less;
      if (!sort_less(sort, values[count], values[count - 1], &less))
        return false;
      if (less != descending)
        break;
    }
  }
  if (descending) {
    for (size_t i = 0; i < count / 2; i++) {
      tsv value = values[i];
      values[i] = values[count - i - 1];
      values[count - i - 1] = value;
    }
  }
  if (!insert_sort(sort, values, count, minimum))
    return false;
  *length = count > minimum ? count : minimum;
  return true;
}

static bool before_pivot(tssort *sort, tsv item, tsv pivot, bool upper,
                         bool *before) {
  if (!upper)
    return sort_less(sort, item, pivot, before);
  if (!sort_less(sort, pivot, item, before))
    return false;
  *before = !*before;
  return true;
}

// Find the lower or upper insertion bound, probing exponentially from a
// known starting position before narrowing the interval by binary search.
static bool gallop(tssort *sort, const tsv *items, size_t length, tsv pivot,
                   size_t hint, bool upper, size_t *bound) {
  bool before;
  if (!before_pivot(sort, items[hint], pivot, upper, &before))
    return false;
  bool right = before;
  size_t limit = right ? length - hint : hint + 1;
  size_t step = 1, previous = 0;
  for (; step < limit; step = step >= limit / 2 ? limit : step * 2 + 1) {
    size_t index = right ? hint + step : hint - step;
    if (!before_pivot(sort, items[index], pivot, upper, &before))
      return false;
    if (before != right)
      break;
    previous = step;
  }
  size_t low = right ? hint + previous + 1 : hint + 1 - step;
  size_t high = right ? hint + step : hint - previous;
  while (low < high) {
    size_t index = low + (high - low) / 2;
    if (!before_pivot(sort, items[index], pivot, upper, &before))
      return false;
    if (before)
      low = index + 1;
    else
      high = index;
  }
  *bound = low;
  return true;
}

typedef struct {
  tsv *destination;
  const tsv *source[2];
  ptrdiff_t output, next[2];
  size_t remaining[2];
  int direction;
  unsigned buffered;
} tsmerge;

static void merge_take(tsmerge *merge, unsigned side, size_t count) {
  if (!count)
    return;
  ptrdiff_t delta = (ptrdiff_t)count * merge->direction;
  ptrdiff_t offset = merge->direction > 0 ? 0 : delta + 1;
  memmove(merge->destination + merge->output + offset,
          merge->source[side] + merge->next[side] + offset,
          count * sizeof(tsv));
  merge->next[side] += delta;
  merge->output += delta;
  merge->remaining[side] -= count;
}

static bool merge_finished(const tsmerge *merge) {
  return merge->remaining[merge->buffered] <= 1 ||
         merge->remaining[1 - merge->buffered] == 0;
}

static bool merge_gallop(tssort *sort, tsmerge *merge, unsigned side,
                         size_t *taken) {
  size_t count = merge->remaining[side];
  bool forward = merge->direction > 0;
  const tsv *items = merge->source[side] + merge->next[side] -
                     (forward ? 0 : (ptrdiff_t)count - 1);
  tsv pivot = merge->source[1 - side][merge->next[1 - side]];
  size_t bound;
  if (!gallop(sort, items, count, pivot, forward ? 0 : count - 1, side == 0,
              &bound))
    return false;
  *taken = forward ? bound : count - bound;
  merge_take(merge, side, *taken);
  return true;
}

static bool sort_merge(tssort *sort, tsv *values, size_t a, size_t b) {
  size_t first;
  if (!gallop(sort, values, a, values[a], 0, true, &first))
    return false;
  values += first;
  a -= first;
  if (!a)
    return true;
  if (!gallop(sort, values + a, b, values[a - 1], b - 1, false, &b))
    return false;
  if (!b)
    return true;

  unsigned buffered = a <= b ? 0 : 1;
  bool forward = buffered == 0;
  size_t count = forward ? a : b;
  if (count > sort->scratch_size) {
    sort->scratch = xrealloc(sort->scratch, count * sizeof *sort->scratch);
    sort->scratch_size = count;
  }
  memcpy(sort->scratch, forward ? values : values + a, count * sizeof *values);
  tsmerge merge = {
      .destination = values,
      .source = {forward ? sort->scratch : values,
                 forward ? values : sort->scratch},
      .output = forward ? 0 : (ptrdiff_t)(a + b - 1),
      .next = {forward ? 0 : (ptrdiff_t)a - 1,
               forward ? (ptrdiff_t)a : (ptrdiff_t)b - 1},
      .remaining = {a, b},
      .direction = forward ? 1 : -1,
      .buffered = buffered,
  };
  merge_take(&merge, 1 - buffered, 1);
  unsigned threshold = sort->gallop_threshold;
  while (!merge_finished(&merge)) {
    unsigned streak[2] = {0, 0};
    do {
      bool right_less;
      if (!sort_less(sort, merge.source[1][merge.next[1]],
                     merge.source[0][merge.next[0]], &right_less))
        return false;
      unsigned side = right_less == forward ? 1 : 0;
      merge_take(&merge, side, 1);
      streak[side]++;
      streak[1 - side] = 0;
    } while (!merge_finished(&merge) && streak[0] < threshold &&
             streak[1] < threshold);
    if (merge_finished(&merge))
      break;

    enum { GALLOP_WINS = 7 };
    size_t wins[2];
    threshold++;
    do {
      if (threshold > 1)
        threshold--;
      sort->gallop_threshold = threshold;
      for (unsigned side = 0; side < 2; side++) {
        if (!merge_gallop(sort, &merge, side, &wins[side]))
          return false;
        if (merge_finished(&merge))
          goto finish;
        merge_take(&merge, 1 - side, 1);
        if (merge_finished(&merge))
          goto finish;
      }
    } while (wins[0] >= GALLOP_WINS || wins[1] >= GALLOP_WINS);
    sort->gallop_threshold = ++threshold;
  }
finish:
  merge_take(&merge, 1 - buffered, merge.remaining[1 - buffered]);
  merge_take(&merge, buffered, merge.remaining[buffered]);
  return true;
}

// Merge until the run lengths grow strictly enough toward the bottom of
// the stack. Once all runs are found, merge the rest in the same order.
static bool sort_collapse(tssort *sort, tsv *values, tssort_run *runs,
                          size_t *pending, bool force) {
  while (*pending > 1) {
    size_t i = *pending - 2;
    size_t a = runs[i].count, b = runs[i + 1].count;
    bool invariant = (i == 0 || runs[i - 1].count > a + b) &&
                     (i < 2 || runs[i - 2].count > runs[i - 1].count + a);
    if (!force && invariant && a > b)
      break;
    if ((force || !invariant) && i && runs[i - 1].count < b)
      i--;
    if (!sort_merge(sort, values + runs[i].start, runs[i].count,
                    runs[i + 1].count))
      return false;
    runs[i].count += runs[i + 1].count;
    if (i + 2 < *pending)
      runs[i + 1] = runs[i + 2];
    --*pending;
  }
  return true;
}

static bool stable_sort(tsv *values, size_t count, tsv compare) {
  tssort sort = {.compare = compare, .gallop_threshold = 7};
  if (count < 8)
    return insert_sort(&sort, values, 1, count);
  size_t minimum = count;
  size_t remainder = 0;
  for (; minimum >= 64; minimum /= 2)
    remainder |= minimum % 2;
  minimum += remainder;
  tssort_run runs[85];
  size_t pending = 0;
  bool success = false;
  for (size_t i = 0; i < count;) {
    size_t available = count - i, run;
    if (!sort_run(&sort, values + i, available,
                  available < minimum ? available : minimum, &run))
      goto done;
    runs[pending++] = (tssort_run){i, run};
    i += run;
    if (!sort_collapse(&sort, values, runs, &pending, false))
      goto done;
  }
  success = sort_collapse(&sort, values, runs, &pending, true);
done:
  free(sort.scratch);
  return success;
}
