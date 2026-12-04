// Included by the console formatter. Offsets refer to its UTF-16 output
// buffer and remain valid if recursive formatting reallocates that buffer.

typedef struct tsinspect_frame {
  struct tsinspect_frame *parent;
  tsv value;
  unsigned id;
} tsinspect_frame;

typedef struct {
  unsigned next_id;
  unsigned depth_limit;
  unsigned compact;
  unsigned break_length;
  bool show_hidden;
  bool show_proxy;
  bool error_stacks;
  bool expand_properties;
} tsinspect_options;

static void put_inspect(console_line *line, tsv value);

static void put_indent(console_line *line, unsigned n) {
  put_unit(line, '\n');
  for (unsigned i = 0; i < n; i++)
    put_unit(line, ' ');
}

STATIC_STR(inspect_stack_key, "stack")
STATIC_STR(inspect_errors_key, "errors")

typedef struct {
  const uint16_t *units;
  uint32_t len;
} inspect_span;

static inspect_span inspect_error_suffix(void) {
  static const uint16_t units[] = {'E', 'r', 'r', 'o', 'r'};
  return (inspect_span){units, 5};
}

static bool inspect_span_eq(inspect_span a, inspect_span b) {
  return a.len == b.len &&
         (!a.len || !memcmp(a.units, b.units, a.len * sizeof *a.units));
}

static bool inspect_span_has(inspect_span text, inspect_span part) {
  if (part.len > text.len)
    return false;
  for (uint32_t i = 0; i + part.len <= text.len; ++i)
    if (inspect_span_eq((inspect_span){text.units + i, part.len}, part))
      return true;
  return false;
}

static int64_t inspect_span_find(inspect_span text, const char *needle,
                                 uint32_t from) {
  uint32_t n = (uint32_t)strlen(needle);
  for (uint32_t i = from; i + n <= text.len; ++i) {
    uint32_t j = 0;
    while (j < n && text.units[i + j] == (uint8_t)needle[j])
      ++j;
    if (j == n)
      return i;
  }
  return -1;
}

// Splits text at '\n' like String.prototype.split. The caller frees.
static inspect_span *inspect_split_lines(inspect_span text, uint32_t *count) {
  uint32_t n = 1;
  for (uint32_t i = 0; i < text.len; ++i)
    n += text.units[i] == '\n';
  inspect_span *lines = xrealloc(NULL, n * sizeof *lines);
  uint32_t start = 0, k = 0;
  for (uint32_t i = 0; i <= text.len; ++i)
    if (i == text.len || text.units[i] == '\n') {
      lines[k++] = (inspect_span){text.units + start, i - start};
      start = i + 1;
    }
  *count = n;
  return lines;
}

// Node v26.13.1 lib/internal/util/inspect.js identicalSequenceRange.
static uint32_t inspect_identical_sequence(const inspect_span *a, uint32_t an,
                                           const inspect_span *b, uint32_t bn,
                                           uint32_t *offset) {
  for (uint32_t i = 0; i + 3 < an; ++i) {
    uint32_t pos = 0;
    while (pos < bn && !inspect_span_eq(b[pos], a[i]))
      ++pos;
    if (pos == bn)
      continue;
    uint32_t rest = bn - pos;
    if (rest <= 3)
      continue;
    uint32_t len = 1, max = an - i < rest ? an - i : rest;
    while (max > len && inspect_span_eq(a[i + len], b[pos + len]))
      ++len;
    if (len > 3) {
      *offset = i;
      return len;
    }
  }
  return 0;
}

static bool inspect_error_class_unit(uint16_t c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '_' || c == ' ' || c == '[' ||
         c == ']' || c == '(' || c == ')' || c == '-';
}

// The name a stack of a null-prototype error starts with: Node matches
// /^([A-Z][a-z_ A-Z0-9[\]()-]+)(?::|\n {4}at)/ or /^([a-z_A-Z0-9-]*Error)$/.
static uint32_t inspect_null_error_name(inspect_span stack) {
  if (stack.len && stack.units[0] >= 'A' && stack.units[0] <= 'Z') {
    uint32_t end = 1;
    while (end < stack.len && inspect_error_class_unit(stack.units[end]))
      ++end;
    if (end > 1 && end < stack.len &&
        (stack.units[end] == ':' ||
         inspect_span_find(stack, "\n    at", end) == (int64_t)end))
      return end;
  }
  if (stack.len >= 5 &&
      inspect_span_eq((inspect_span){stack.units + stack.len - 5, 5},
                      inspect_error_suffix())) {
    for (uint32_t i = 0; i + 5 < stack.len; ++i) {
      uint16_t c = stack.units[i];
      if (c == ' ' || c == '[' || c == ']' || c == '(' || c == ')' ||
          !inspect_error_class_unit(c))
        return 0;
    }
    return stack.len;
  }
  return 0;
}

// getPrefix(constructor, tag, fallback) without its trailing space.
static void put_inspect_prefix(console_line *line, tsstr *constructor,
                               tsstr *tag, inspect_span fallback) {
  if (!constructor) {
    put_unit(line, '[');
    put_units(line, fallback.units, fallback.len);
    put_cstr(line, ": null prototype]");
    if (tag &&
        !inspect_span_eq(fallback, (inspect_span){tag->units, tag->len})) {
      put_cstr(line, " [");
      put_str(line, tag);
      put_unit(line, ']');
    }
    return;
  }
  put_str(line, constructor);
  if (tag && !str_eq(tag, constructor)) {
    put_cstr(line, " [");
    put_str(line, tag);
    put_unit(line, ']');
  }
}

// Node v26.13.1 formatError after the stack string is read: improveStack,
// the bracket for a stack without frames, frames shared with the cause and
// the indentation of a nested error.
static void put_inspect_error_text(console_line *line, tsstr *text,
                                   tsstr *constructor, tsstr *tag, tsv name,
                                   tsv message, tsstr *cause_stack,
                                   unsigned indent) {
  CONSOLE_LINE(improved);
  inspect_span stack = {text->units, text->len};
  if (is_str(name)) {
    inspect_span label = {as_str(name)->units, as_str(name)->len};
    uint32_t len = label.len;
    bool regular = !constructor ||
                   (len >= 5 &&
                    inspect_span_eq((inspect_span){label.units + len - 5, 5},
                                    inspect_error_suffix()) &&
                    stack.len >= len &&
                    inspect_span_eq((inspect_span){stack.units, len}, label) &&
                    (stack.len == len || stack.units[len] == ':' ||
                     stack.units[len] == '\n'));
    if (regular) {
      inspect_span fallback = inspect_error_suffix();
      if (!constructor) {
        len = inspect_null_error_name(stack);
        if (len)
          fallback = (inspect_span){stack.units, len};
      }
      CONSOLE_LINE(prefix);
      put_inspect_prefix(&prefix, constructor, tag, fallback);
      inspect_span prefix_text = {prefix.units, (uint32_t)prefix.len};
      if (!inspect_span_eq(label, prefix_text)) {
        put_units(&improved, prefix.units, prefix.len);
        if (inspect_span_has(prefix_text, label)) {
          if (!len)
            put_cstr(&improved, ": ");
        } else {
          put_cstr(&improved, " [");
          put_units(&improved, label.units, label.len);
          put_unit(&improved, ']');
        }
        put_units(&improved, stack.units + (len ? len : 0),
                  stack.len - (len ? len : 0));
        stack = (inspect_span){improved.units, (uint32_t)improved.len};
      }
      dispose_line(&prefix);
    }
  }

  int64_t pos = -1;
  if (truthy(message)) {
    tsstr *search = is_str(message) ? as_str(message) : to_string(message);
    if (!search) {
      take_pending_exception();
    } else {
      int64_t at = -1;
      for (uint32_t i = 0;
           search->len <= stack.len && i + search->len <= stack.len; ++i)
        if (inspect_span_eq((inspect_span){stack.units + i, search->len},
                            (inspect_span){search->units, search->len})) {
          at = i;
          break;
        }
      if (at > 0)
        pos = at + search->len;
    }
  }
  int64_t frames_at =
      inspect_span_find(stack, "\n    at", pos < 0 ? 0 : (uint32_t)pos);
  CONSOLE_LINE(out);
  if (frames_at < 0) {
    put_unit(&out, '[');
    put_units(&out, stack.units, stack.len);
    put_unit(&out, ']');
  } else {
    put_units(&out, stack.units, (size_t)frames_at);
    uint32_t count;
    inspect_span *frames =
        inspect_split_lines((inspect_span){stack.units + frames_at + 1,
                                           stack.len - (uint32_t)frames_at - 1},
                            &count);
    uint32_t skip_at = 0, skipped = 0;
    if (cause_stack) {
      inspect_span cause = {cause_stack->units, cause_stack->len};
      int64_t cause_at = inspect_span_find(cause, "\n    at", 0);
      if (cause_at >= 0) {
        uint32_t cause_count;
        inspect_span *cause_frames = inspect_split_lines(
            (inspect_span){cause.units + cause_at + 1,
                           cause.len - (uint32_t)cause_at - 1},
            &cause_count);
        uint32_t offset = 0;
        uint32_t len = inspect_identical_sequence(frames, count, cause_frames,
                                                  cause_count, &offset);
        if (len) {
          skip_at = offset + 1;
          skipped = len - 2;
        }
        free(cause_frames);
      }
    }
    for (uint32_t i = 0; i < count; ++i) {
      put_unit(&out, '\n');
      if (skipped && i == skip_at) {
        char note[80];
        int n = snprintf(note, sizeof note,
                         "    ... %u lines matching cause stack trace ...",
                         skipped);
        put_ascii(&out, note, (size_t)n);
        i += skipped - 1;
        continue;
      }
      put_units(&out, frames[i].units, frames[i].len);
    }
    free(frames);
  }
  uint32_t start = 0;
  for (uint32_t i = 0; i < out.len; ++i)
    if (indent && out.units[i] == '\n') {
      put_units(line, out.units + start, i - start);
      put_indent(line, indent);
      start = i + 1;
    }
  put_units(line, out.units + start, out.len - start);
  dispose_line(&out);
  dispose_line(&improved);
}

static void put_identifier(console_line *line, tsstr *key, bool visible) {
  if (symbol_key(key)) {
    if (!visible)
      put_unit(line, '[');
    put_str(line, symbol_description_string(key));
    if (!visible)
      put_unit(line, ']');
    return;
  }
  if (!visible) {
    put_unit(line, '[');
    put_str(line, key);
    put_unit(line, ']');
    return;
  }
  bool ident = key->len != 0;
  for (uint32_t i = 0; i < key->len && ident; i++) {
    uint16_t c = key->units[i];
    ident = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
            c == '$' || (i > 0 && c >= '0' && c <= '9');
  }
  if (str_eq(key, key_proto())) {
    put_cstr(line, "['__proto__']");
  } else if (ident) {
    put_str(line, key);
  } else {
    put_quoted(line, key->units, key->len);
  }
}

static tsstr *constructor_label(tsv value) {
  for (tsv p = value; is_object(p); p = as_object(p)->properties.prototype) {
    if (is_function(p))
      init_function(p);
    uint32_t i = own_index(as_object(p), key_constructor());
    if (i != UINT32_MAX && !(fields_of(as_object(p))[i].flags & ACCESSOR)) {
      tsv constructor = get_own(as_object(p), i, p);
      if (constructor == builtin_Object)
        return NULL;
      if (is_function(constructor)) {
        init_function(constructor);
        tsobject *fn = as_object(constructor);
        if (as_function(constructor)->class) {
          tsv name = get_property(constructor, key_name());
          if (name == TSV_EXCEPTION)
            return NULL;
          if (is_str(name) && !as_str(name)->len)
            continue;
          tsv prototype = as_function(constructor)->class->prototype;
          for (tsv q = as_object(value)->properties.prototype; is_object(q);
               q = as_object(q)->properties.prototype) {
            if (q == prototype) {
              name = get_property(constructor, key_name());
              return name == TSV_EXCEPTION ? NULL : to_string(name);
            }
          }
          continue;
        }
        uint32_t name_index = own_index(fn, key_name());
        uint32_t proto_index = own_index(fn, key_prototype());
        if (name_index != UINT32_MAX && proto_index != UINT32_MAX &&
            !(fields_of(fn)[name_index].flags & ACCESSOR) &&
            !(fields_of(fn)[proto_index].flags & ACCESSOR)) {
          tsv name = get_own(fn, name_index, constructor);
          tsv proto = get_own(fn, proto_index, constructor);
          for (tsv q = as_object(value)->properties.prototype; is_object(q);
               q = as_object(q)->properties.prototype)
            if (q == proto && is_str(name) && as_str(name)->len)
              return as_str(name);
        }
      }
    }
  }
  return NULL;
}

static tsstr *inspect_to_string_tag(tsv value, bool show_hidden) {
  tsstr *key = well_known_toStringTag();
  tspending_exception previous = take_pending_exception();
#ifndef TSLLVM_CONSOLE_COMPILER
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, &previous.value, 1, HEAP_ROOT_BOXED);
#endif
  tsv tag = get_property(value, key);
#ifndef TSLLVM_CONSOLE_COMPILER
  tsllvm_rt_heap_pop_roots(&roots);
#endif
  if (tag == TSV_EXCEPTION || previous.value != TSV_HOLE)
    restore_pending_exception(previous);
  if (!is_str(tag) || !as_str(tag)->len)
    return NULL;
  tsobject *obj = as_object(value);
  uint64_t slot = own_slot(obj, key);
  if (slot != MISSING_SLOT &&
      (show_hidden || (slot_flags(obj, slot) & ENUMERABLE)))
    return NULL;
  return as_str(tag);
}

static void put_object_label(console_line *line, tsv value, tsstr *label,
                             bool null_proto, bool show_hidden) {
  tsstr *tag = inspect_to_string_tag(value, show_hidden);
  if (null_proto) {
    put_cstr(line, "[Object: null prototype]");
    if (!tag || str_eq(tag, ascii("Object")))
      return;
  } else if (!tag) {
    if (label)
      put_str(line, label);
    return;
  } else {
    label = label ? label : ascii("Object");
    uint32_t suffix = 0;
    for (uint32_t i = 1; i < tag->len; i++)
      if (tag->units[i] == '.')
        suffix = i + 1;
    if (tag->len - suffix == label->len &&
        memcmp(tag->units + suffix, label->units,
               label->len * sizeof *tag->units) == 0) {
      put_str(line, tag);
      return;
    }
    put_str(line, label);
  }
  put_cstr(line, " [");
  put_str(line, tag);
  put_unit(line, ']');
}

static void put_class_label(console_line *line, tsv value) {
  uint32_t index = own_index(as_object(value), key_name());
  tsv name = index == UINT32_MAX ? TSV_UNDEFINED
                                 : get_own(as_object(value), index, value);
  if (name == TSV_EXCEPTION)
    return;
  tsstr *label = truthy(name) ? to_string(name) : ascii("(anonymous)");
  if (!label)
    return;
  put_cstr(line, "[class ");
  put_str(line, label);
  tsv base = tsllvm_rt_home_base(value);
  if (base == TSV_NULL) {
    put_cstr(line, " extends [null prototype]");
  } else if (base != function_prototype) {
    if (!is_function(base))
      put_cstr(line, " [Object]");
    tsv base_name = get_property(base, key_name());
    if (base_name == TSV_EXCEPTION)
      return;
    if (truthy(base_name)) {
      tsstr *text = to_string(base_name);
      if (!text)
        return;
      put_cstr(line, " extends ");
      put_str(line, text);
    }
  }
  put_unit(line, ']');
}

typedef enum {
  INSPECT_OWN,
  INSPECT_BINARY_BYTES,
  INSPECT_BINARY_LENGTH,
  INSPECT_BINARY_OFFSET,
  INSPECT_BINARY_BUFFER,
  INSPECT_ELEMENT_SIZE,
  INSPECT_ELEMENT_COUNT,
} tsinspect_kind;

typedef struct {
  tsorderedkey property;
  uint64_t omitted;
  tsinspect_kind kind;
  bool remaining;
} tsinspect_entry;

// Node v26.13.1 getFunctionBase for a function that inherits
// Function.prototype directly.
static void put_function_base(console_line *line, tsv value, tsstr *label) {
  tsv name = get_property(value, key_name());
  tsstr *text = NULL;
  if (name == TSV_EXCEPTION)
    take_pending_exception();
  else if (!is_str(name) || as_str(name)->len)
    text = is_str(name) ? as_str(name) : to_string(name);
  if (!text && pending_exception != TSV_HOLE)
    return;
  put_cstr(line, text ? "[Function: " : "[Function (anonymous)");
  if (text)
    put_str(line, text);
  put_unit(line, ']');
  if (!label || !str_eq(label, ascii("Function"))) {
    put_unit(line, ' ');
    put_str(line, label ? label : ascii("Object"));
  }
}

static tsinspect_entry *inspect_entries(tsobject *obj, bool hidden,
                                        uint32_t *count) {
  uint32_t keys_count;
  tsorderedkey *keys = ordered_keys_limited(obj, !hidden, &keys_count, 100);
  tsinspect_entry *entries =
      xrealloc(NULL, ((size_t)keys_count + 101) * sizeof *entries);
  uint32_t i = 0;
  *count = 0;
  if (obj->header.kind == TSV_HEAP_ARRAY) {
    uint32_t length = ((tsarray *)obj)->length;
    uint32_t index = 0;
    while (index < length && *count < 100) {
      uint32_t next = i < keys_count && keys[i].index != UINT32_MAX
                          ? keys[i].index
                          : length;
      if (next > index) {
        entries[(*count)++] = (tsinspect_entry){.omitted = next - index};
        index = next;
      } else {
        entries[(*count)++] = (tsinspect_entry){.property = keys[i++]};
        index++;
      }
    }
    if (index < length)
      entries[(*count)++] =
          (tsinspect_entry){.omitted = length - index, .remaining = true};
    while (i < keys_count && keys[i].index != UINT32_MAX)
      i++;
  } else if (is_typed_array(obj)) {
    uint64_t length = typed_array_length((tsview *)obj);
    uint32_t shown = length > 100 ? 100 : (uint32_t)length;
    for (; i < shown; i++)
      entries[(*count)++] = (tsinspect_entry){.property = keys[i]};
    if (length > shown)
      entries[(*count)++] =
          (tsinspect_entry){.omitted = length - shown, .remaining = true};
    if (hidden) {
      entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_ELEMENT_SIZE};
      entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_ELEMENT_COUNT};
      entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_BINARY_LENGTH};
      entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_BINARY_OFFSET};
      entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_BINARY_BUFFER};
    }
  } else if (RT_LINKED(TSLLVM_LINK_BINARY) &&
             obj->header.kind == TSV_HEAP_BUFFER) {
    entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_BINARY_BYTES};
    entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_BINARY_LENGTH};
  } else if (RT_LINKED(TSLLVM_LINK_BINARY) &&
             obj->header.kind == TSV_HEAP_DATA_VIEW) {
    entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_BINARY_LENGTH};
    entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_BINARY_OFFSET};
    entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_BINARY_BUFFER};
  }
  for (; i < keys_count; i++)
    entries[(*count)++] = (tsinspect_entry){.property = keys[i]};
  free(keys);
  return entries;
}

static uint32_t inspect_error_entries(tsv value, tsstr *stack,
                                      tsinspect_entry *entries,
                                      uint32_t count) {
  tsobject *obj = as_object(value);
  uint32_t kept = 0;
  for (uint32_t i = 0; i < count; ++i) {
    tsorderedkey prop = entries[i].property;
    if (str_eq(prop.key, inspect_stack_key()))
      continue;
    if ((str_eq(prop.key, key_name()) || str_eq(prop.key, key_message())) &&
        !(slot_flags(obj, prop.slot) & ACCESSOR)) {
      tsv field = get_own(obj, prop.slot, value);
      if (!is_str(field) || find_string_units(stack, as_str(field), 0) >= 0)
        continue;
    }
    entries[kept++] = entries[i];
  }

  // The ordinary key projection reserves space for synthetic entries.
  tsstr *special[] = {key_cause(), inspect_errors_key(), key_error(),
                      key_suppressed()};
  for (size_t i = 0; i < sizeof special / sizeof special[0]; ++i) {
    uint64_t slot = own_slot(obj, special[i]);
    if (slot == MISSING_SLOT || slot_flags(obj, slot) & ENUMERABLE)
      continue;
    if (special[i] == inspect_errors_key() &&
        ((slot_flags(obj, slot) & ACCESSOR) ||
         !is_array(get_own(obj, slot, value))))
      continue;
    entries[kept++] =
        (tsinspect_entry){.property = {special[i], UINT32_MAX, slot}};
  }
  return kept;
}

static bool group_inspect_array(console_line *line, const size_t *ends,
                                uint32_t count, size_t content, unsigned indent,
                                const tsinspect_options *options,
                                bool numeric) {
  if (count <= 6 || !options->compact)
    return false;
  uint32_t grouped = count > 100 ? count - 1 : count;
  size_t total = 0, widest = 0;
  size_t *lengths = xrealloc(NULL, count * sizeof *lengths);
  size_t begin = content + indent + 3;
  for (uint32_t i = 0; i < count; i++) {
    size_t length = ends[i] - begin;
    lengths[i] = length;
    if (i < grouped) {
      if (length > widest)
        widest = length;
      total += length + 2;
    }
    begin = ends[i] + indent + 4;
  }
  size_t actual = widest + 2;
  if (actual * 3 + indent >= options->break_length ||
      (total <= 5 * actual && widest > 6)) {
    free(lengths);
    return false;
  }
  double bias = fmax(actual - 3.0 - sqrt(actual - (double)total / count), 1);
  unsigned cols =
      (unsigned)fmin(fmin(round(sqrt(2.5 * bias * grouped) / bias),
                          (options->break_length - indent) / actual),
                     fmin(options->compact * 4, 15));
  if (cols <= 1) {
    free(lengths);
    return false;
  }
  size_t widths[15] = {0};
  for (uint32_t i = 0; i < grouped; i++)
    if (lengths[i] > widths[i % cols])
      widths[i % cols] = lengths[i];

  size_t bytes = (line->len - content) * sizeof *line->units;
  uint16_t *items = xrealloc(NULL, bytes);
  memcpy(items, line->units + content, bytes);
  line->len = content;
  for (uint32_t i = 0; i < count; i++) {
    unsigned column = i % cols;
    bool extra = i == grouped;
    if (!column || extra) {
      if (i)
        put_unit(line, ',');
      put_indent(line, indent + 2);
    } else if (numeric) {
      put_cstr(line, ", ");
    }
    size_t padding = extra ? 0 : widths[column] - lengths[i];
    if (numeric)
      for (size_t j = 0; j < padding; j++)
        put_unit(line, ' ');
    put_units(line, items + ends[i] - content - lengths[i], lengths[i]);
    if (!numeric && column + 1 < cols && i + 1 < grouped) {
      put_cstr(line, ", ");
      for (size_t j = 0; j < padding; j++)
        put_unit(line, ' ');
    }
  }
  free(items);
  free(lengths);
  return true;
}

static void put_wrapper_label(console_line *line, tsv wrapped,
                              bool null_proto) {
  put_unit(line, '[');
  put_cstr(line, is_str(wrapped)      ? "String"
                 : is_num(wrapped)    ? "Number"
                 : is_symbol(wrapped) ? "Symbol"
                 : is_bigint(wrapped) ? "BigInt"
                                      : "Boolean");
  if (null_proto)
    put_cstr(line, " (null prototype)");
  put_cstr(line, ": ");
  if (is_str(wrapped)) {
    tsstr *text = as_str(wrapped);
    put_quoted(line, text->units, text->len);
  } else {
    put_inspect(line, wrapped);
  }
  put_unit(line, ']');
}

typedef struct {
  tsiterator_record record;
  double limit, remaining;
  size_t shown;
  bool active;
} tsinspect_collection;

typedef enum {
  INSPECT_COLLECTION_DONE,
  INSPECT_COLLECTION_ITEM,
  INSPECT_COLLECTION_REMAINING,
} tsinspect_collection_entry;

static bool open_inspect_collection(tsinspect_collection *format, tsv value,
                                    bool map, bool null_proto) {
  if (null_proto) {
    // Node uses a fresh built-in iterator when the collection has no prototype.
    value = collection_make_iterator(
        as_collection(value), map ? COLLECTION_ENTRIES : COLLECTION_VALUES,
        NULL);
  }
  tsv length = get_property(value, collection_size_key());
  tsv limit = tsllvm_rt_unary_plus(length);
  if (limit == TSV_EXCEPTION)
    return false;
  double size = to_d(limit);
  format->limit = isnan(size) ? size : fmin(100, size);
  tsv numeric_length = tsllvm_rt_unary_plus(length);
  if (numeric_length == TSV_EXCEPTION)
    return false;
  format->remaining = to_d(numeric_length) - format->limit;
  if (!iterator_open(&format->record, value, "value is not iterable",
                     sizeof("value is not iterable") - 1))
    return false;
  format->active = true;
  return true;
}

static bool inspect_map_entry(tsv item, tsv *key, tsv *value) {
  if (nullish(item)) {
    PROPERTY_ERROR(ascii("Cannot destructure property '0' of '.for' as it is "),
                   diagnostic_value(item), ascii("."));
    return false;
  }
  tsv pair = to_object(item);
  if (pair == TSV_EXCEPTION)
    return false;
  *key = indexed_get(pair, 0, false);
  if (*key == TSV_EXCEPTION)
    return false;
  *value = indexed_get(pair, 1, false);
  return *value != TSV_EXCEPTION;
}

static tsinspect_collection_entry
inspect_collection_step(tsinspect_collection *format, bool map, tsv *key,
                        tsv *payload) {
  tsiterator_record *record = &format->record;
  if (format->active) {
    if (map && record->collection &&
        record->collection_mode == COLLECTION_ENTRIES &&
        as_collection(record->collection)->kind == COLLECTION_MAP) {
      tscollection_entry *entry = advance_collection_iterator(record);
      if (entry) {
        const tsordered_table *table =
            &as_collection(record->collection)->data.table;
        *key = collection_entry_key(table, entry);
        *payload = entry->value;
      }
    } else {
      tsv item = iterator_step(record, true);
      if (item == TSV_EXCEPTION)
        return INSPECT_COLLECTION_DONE;
      if (!record->done) {
        *key = item;
        if (map && !inspect_map_entry(item, key, payload)) {
          iterator_close_throw(record);
          return INSPECT_COLLECTION_DONE;
        }
      }
    }
    if (!record->done &&
        (isnan(format->limit) || (double)format->shown < format->limit)) {
      format->shown++;
      return INSPECT_COLLECTION_ITEM;
    }
    format->active = false;
    if (iterator_close(record) == TSV_EXCEPTION)
      return INSPECT_COLLECTION_DONE;
  }
  if (format->remaining > 0) {
    *key = from_d(format->remaining);
    format->remaining = 0;
    return INSPECT_COLLECTION_REMAINING;
  }
  return INSPECT_COLLECTION_DONE;
}

static unsigned inspect_object(console_line *line, tsv value,
                               tsinspect_options *options,
                               tsinspect_frame *parent, unsigned depth);

static void inspect_child(console_line *line, tsv child,
                          tsinspect_options *options, tsinspect_frame *frame,
                          unsigned depth, unsigned *max_depth) {
  if (is_proxy(child) || is_plain_object(child) ||
      (RT_LINKED(TSLLVM_LINK_STACKS) && options->error_stacks &&
       is_error(child)) ||
      (is_function(child) && as_function(child)->class) ||
      inspect_plain_function(child)) {
    unsigned child_depth =
        inspect_object(line, child, options, frame, depth + 1);
    if (child_depth > *max_depth)
      *max_depth = child_depth;
  } else if (options->show_hidden && is_function(child) &&
             !as_function(child)->ordinary) {
    put_inspect_function(line, as_function(child), true);
  } else if (is_str(child)) {
    put_inspect_string_at_indent(line, as_str(child), (depth + 1) * 2,
                                 options->break_length);
  } else {
    put_inspect(line, child);
  }
}

static tsv inspect_error_text(tsv value, tsinspect_options *options,
                              tsinspect_frame *frame) {
  tsv stack = get_property(value, inspect_stack_key());
  if (stack == TSV_EXCEPTION) {
    take_pending_exception();
    return stack_error_header(value);
  }
  if (is_str(stack) && as_str(stack)->len)
    return stack;
  if (!truthy(stack))
    return stack_error_header(value);

  tsv rooted[] = {value, stack};
#ifndef TSLLVM_CONSOLE_COMPILER
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, rooted, 2, HEAP_ROOT_BOXED);
#endif
  CONSOLE_LINE(details);
  put_indent(&details, 4);
  unsigned stack_depth = 2;
  bool expand_properties = options->expand_properties;
  options->expand_properties = true;
  inspect_child(&details, rooted[1], options, frame, 1, &stack_depth);
  options->expand_properties = expand_properties;
  tsv header = pending_exception == TSV_HOLE ? stack_error_header(rooted[0])
                                             : TSV_EXCEPTION;
  tsstr_builder text = {0};
  bool ok = header != TSV_EXCEPTION &&
            str_builder_append_string(&text, as_str(header)) &&
            str_builder_append(&text, details.units, details.len);
  dispose_line(&details);
#ifndef TSLLVM_CONSOLE_COMPILER
  tsllvm_rt_heap_pop_roots(&roots);
#endif
  return str_builder_finish(&text, ok);
}

static tsv inspect_error_field(tsv value, tsstr *key) {
  tsv field = get_property(value, key);
  if (field == TSV_EXCEPTION) {
    take_pending_exception();
    return TSV_UNDEFINED;
  }
  return field;
}

static tsstr *inspect_error_constructor(tsv value) {
  tsstr *label = constructor_label(value);
  return label ? label : ascii("Object");
}

static void put_inspect_error(console_line *line, tsv value, tsv text,
                              tsstr *constructor, tsstr *tag,
                              tsinspect_options *options,
                              tsinspect_frame *frame, unsigned indent) {
  // Node reads message and name, then the cause while splitting frames.
  tsv rooted[] = {value, text, TSV_UNDEFINED, TSV_UNDEFINED, TSV_UNDEFINED};
#ifndef TSLLVM_CONSOLE_COMPILER
  tsheap_roots roots;
  tsllvm_rt_heap_push_roots(&roots, rooted, 5, HEAP_ROOT_BOXED);
#endif
  rooted[2] = inspect_error_field(value, key_message());
  rooted[3] = inspect_error_field(value, key_name());
  if (rooted[3] == TSV_UNDEFINED || rooted[3] == TSV_NULL)
    rooted[3] = from_str(ascii("Error"));
  tsv cause = inspect_error_field(rooted[0], key_cause());
  if (is_object(cause) && is_error(cause)) {
    tsv cause_text = inspect_error_text(cause, options, frame);
    if (cause_text == TSV_EXCEPTION)
      take_pending_exception();
    else
      rooted[4] = cause_text;
  }
  put_inspect_error_text(line, as_str(rooted[1]), constructor, tag, rooted[3],
                         rooted[2],
                         is_str(rooted[4]) ? as_str(rooted[4]) : NULL, indent);
#ifndef TSLLVM_CONSOLE_COMPILER
  tsllvm_rt_heap_pop_roots(&roots);
#endif
}

static void put_buffer_contents(console_line *line, tsbuffer *buffer) {
  if (buffer->detached) {
    put_cstr(line, "(detached)");
    return;
  }
  static const char digits[] = "0123456789abcdef";
  put_cstr(line, "[Uint8Contents]: <");
  uint64_t shown = buffer->length > 100 ? 100 : buffer->length;
  for (uint64_t i = 0; i < shown; i++) {
    if (i)
      put_unit(line, ' ');
    uint8_t byte = buffer->bytes[i];
    put_unit(line, digits[byte >> 4]);
    put_unit(line, digits[byte & 15]);
  }
  if (buffer->length > shown) {
    uint64_t more = buffer->length - shown;
    put_cstr(line, " ... ");
    put_number_raw(line, (double)more);
    put_cstr(line, more == 1 ? " more byte" : " more bytes");
  }
  put_unit(line, '>');
}

static tsv inspect_binary_slot(console_line *line, tsobject *obj,
                               tsinspect_kind kind) {
  static const char *const names[] = {
      [INSPECT_BINARY_LENGTH] = "[byteLength]: ",
      [INSPECT_BINARY_OFFSET] = "[byteOffset]: ",
      [INSPECT_BINARY_BUFFER] = "[buffer]: ",
      [INSPECT_ELEMENT_SIZE] = "[BYTES_PER_ELEMENT]: ",
      [INSPECT_ELEMENT_COUNT] = "[length]: ",
  };
  put_cstr(line, names[kind]);
  if (obj->header.kind == TSV_HEAP_BUFFER)
    return from_d((double)((tsbuffer *)obj)->length);
  tsview *view = (tsview *)obj;
  if (kind == INSPECT_BINARY_BUFFER)
    return view->buffer;
  if (kind == INSPECT_ELEMENT_SIZE)
    return from_d(binary_element_size(view->type));
  if (kind == INSPECT_ELEMENT_COUNT)
    return from_d((double)typed_array_length(view));
  uint64_t length;
  bool valid = view_byte_length(view, &length);
  if (kind == INSPECT_BINARY_OFFSET)
    return valid ? from_d((double)view->offset) : TSV_UNDEFINED;
  return from_d(
      !valid ? 0
      : is_typed_array(obj)
          ? (double)(length - length % binary_element_size(view->type))
          : (double)length);
}

static unsigned inspect_proxy(console_line *line, tsv proxy,
                              tsinspect_options *options,
                              tsinspect_frame *parent, unsigned depth) {
  tsv target = *proxy_target_slot(proxy);
  if (target == TSV_NULL) {
    put_cstr(line, "<Revoked Proxy>");
    return depth;
  }
  unsigned max_depth = depth;
  if (!options->show_proxy) {
    unsigned wrappers = 1;
    while (is_proxy(target)) {
      target = *proxy_target_slot(target);
      if (target == TSV_NULL)
        break;
      ++wrappers;
    }
    for (tsinspect_frame *frame = parent; frame; frame = frame->parent)
      if (frame->value == target)
        return inspect_object(line, target, options, parent, depth);
    for (unsigned i = 0; i < wrappers; ++i)
      put_cstr(line, "Proxy(");
    if (target == TSV_NULL)
      put_cstr(line, "<Revoked Proxy>");
    else
      inspect_child(line, target, options, parent, depth - 1, &max_depth);
    for (unsigned i = 0; i < wrappers; ++i)
      put_unit(line, ')');
    return max_depth;
  }
  if (depth > options->depth_limit) {
    put_cstr(line, "Proxy [Array]");
    return depth;
  }
  CONSOLE_LINE(details);
  inspect_child(&details, target, options, parent, depth, &max_depth);
  size_t target_end = details.len;
  inspect_child(&details, *proxy_handler_slot(proxy), options, parent, depth,
                &max_depth);
  bool multiline = details.len + depth * 2 + 12 > options->break_length;
  for (size_t i = 0; !multiline && i < details.len; ++i)
    multiline = details.units[i] == '\n';
  put_cstr(line, "Proxy [");
  if (multiline)
    put_indent(line, depth * 2 + 2);
  else
    put_unit(line, ' ');
  put_units(line, details.units, target_end);
  put_unit(line, ',');
  if (multiline)
    put_indent(line, depth * 2 + 2);
  else
    put_unit(line, ' ');
  put_units(line, details.units + target_end, details.len - target_end);
  if (multiline)
    put_indent(line, depth * 2);
  else
    put_unit(line, ' ');
  put_unit(line, ']');
  dispose_line(&details);
  return max_depth;
}

static unsigned inspect_object(console_line *line, tsv value,
                               tsinspect_options *options,
                               tsinspect_frame *parent, unsigned depth) {
  for (tsinspect_frame *frame = parent; frame; frame = frame->parent) {
    if (value == frame->value) {
      if (!frame->id)
        frame->id = ++options->next_id;
      put_cstr(line, "[Circular *");
      put_number_raw(line, frame->id);
      put_unit(line, ']');
      return depth;
    }
  }
  if (is_proxy(value))
    return inspect_proxy(line, value, options, parent, depth);
  tsinspect_frame frame = {parent, value, 0};
  tsobject *obj = as_object(value);
  bool class = is_function(value) && as_function(value)->class;
  bool function = inspect_plain_function(value);
  if (function)
    init_function(value);
  bool error_stack =
      RT_LINKED(TSLLVM_LINK_STACKS) && options->error_stacks && is_error(value);
  bool typed = is_typed_array(obj);
  bool array = is_array(value) || typed;
  bool data_view =
      RT_LINKED(TSLLVM_LINK_BINARY) && obj->header.kind == TSV_HEAP_DATA_VIEW;
  bool buffer =
      RT_LINKED(TSLLVM_LINK_BINARY) && obj->header.kind == TSV_HEAP_BUFFER;
  bool null_proto =
      obj->properties.prototype == TSV_NULL && value != object_prototype;
  bool regexp =
      is_regexp(value) && (null_proto || inherits_regexp_prototype(value));
  bool date = is_date(value);
  bool wrapped = obj->has_wrapped && value != builtin_StringPrototype &&
                 value != builtin_NumberPrototype &&
                 value != builtin_BooleanPrototype;
  tsstr *label = class || error_stack || null_proto || wrapped
                     ? NULL
                     : constructor_label(value);
  tscollection *collection = as_collection(value);
  tsordered_table *table = NULL;
  bool map = collection && collection->kind == COLLECTION_MAP;
  bool set = collection && collection->kind == COLLECTION_SET;
  bool weak = collection && (collection->kind == COLLECTION_WEAK_MAP ||
                             collection->kind == COLLECTION_WEAK_SET);
  uint64_t iterator_slot;
  if ((map || set) &&
      (null_proto || lookup(value, well_known_iterator(), &iterator_slot)))
    table = &collection->data.table;
  const char *brand = table || weak ? collection_names[collection->kind] : NULL;
  unsigned indent = depth * 2;
  size_t start = line->len;
  tsstr *stack_text = NULL;
  tsstr *error_constructor = NULL, *error_tag = NULL;
  if (brand) {
    if (null_proto)
      put_unit(line, '[');
    if (label)
      put_str(line, label);
    else
      put_cstr(line, brand);
    if (table && (depth <= options->depth_limit || !table->count)) {
      put_unit(line, '(');
      put_number_raw(line, (double)table->count);
      put_unit(line, ')');
    }
    if (null_proto)
      put_cstr(line, ": null prototype]");
    tsstr *tag = inspect_to_string_tag(value, options->show_hidden);
    if (tag && (!label || !str_eq(label, tag))) {
      put_cstr(line, " [");
      put_str(line, tag);
      put_unit(line, ']');
    }
  } else if (date) {
    if (null_proto) {
      put_cstr(line, "[Date: null prototype] ");
    } else if (label && !str_eq(label, ascii("Date"))) {
      put_str(line, label);
      put_unit(line, ' ');
    }
    if (depth > options->depth_limit) {
      line->len = start;
      put_unit(line, '[');
      put_str(line, label ? label : ascii("Date"));
      put_unit(line, ']');
      return depth - 1;
    }
    put_str(line, date_format(((tsdate *)obj)->value, DATE_ISO));
  } else if (error_stack) {
    tsv text = inspect_error_text(value, options, &frame);
    if (text == TSV_EXCEPTION)
      return depth;
    stack_text = as_str(text);
    error_constructor = null_proto ? NULL : inspect_error_constructor(value);
    error_tag = inspect_to_string_tag(value, options->show_hidden);
    put_inspect_error(line, value, text, error_constructor, error_tag, options,
                      &frame, indent);
  } else if (class) {
    put_class_label(line, value);
  } else if (function) {
    put_function_base(line, value, label);
  } else if (typed || data_view || buffer) {
    const char *name = typed       ? typed_array_name((tsview *)obj)
                       : data_view ? "DataView"
                       : ((tsbuffer *)obj)->shared ? "SharedArrayBuffer"
                                                   : "ArrayBuffer";
    if (null_proto)
      put_unit(line, '[');
    if (label)
      put_str(line, label);
    else
      put_cstr(line, name);
    if (typed) {
      put_unit(line, '(');
      put_number_raw(line, (double)typed_array_length((tsview *)obj));
      put_unit(line, ')');
    }
    if (null_proto) {
      put_cstr(line, ": null prototype]");
    } else if (label && !str_eq(label, ascii(name))) {
      put_cstr(line, " [");
      put_cstr(line, name);
      put_unit(line, ']');
    }
  } else if (array) {
    uint32_t length = ((tsarray *)obj)->length;
    if (null_proto) {
      put_cstr(line, "[Array(");
      put_number_raw(line, length);
      put_cstr(line, "): null prototype]");
    } else if (value == array_prototype) {
      put_cstr(line, "Object(");
      put_number_raw(line, length);
      put_unit(line, ')');
    } else if (label && !str_eq(label, ascii("Array"))) {
      put_str(line, label);
      if (depth <= options->depth_limit) {
        put_unit(line, '(');
        put_number_raw(line, length);
        put_unit(line, ')');
      }
    }
  } else if (regexp) {
    if (null_proto)
      put_cstr(line, "[RegExp: null prototype] ");
    tsv text;
    if (null_proto) {
      tsregexp *object = as_regexp(value);
      tsstr *display =
          rx_display(object->source, rx_flags_string(object->flags));
      text = display ? from_str(display) : TSV_EXCEPTION;
    } else {
      text = rx_to_string(TSV_UNDEFINED, value, NULL, 0, TSV_UNDEFINED);
    }
    if (text == TSV_EXCEPTION)
      return depth;
    put_str(line, as_str(text));
  } else if (obj->properties.module_namespace) {
    put_cstr(line, "[Module: null prototype]");
  } else if (wrapped) {
    put_wrapper_label(line, obj->wrapped, null_proto);
  } else if (obj->properties.arguments && !null_proto) {
    put_cstr(line, "[Arguments]");
  } else if (obj->header.kind == TSV_HEAP_OBJECT) {
    put_object_label(line, value, label, null_proto, options->show_hidden);
  } else if (null_proto) {
    put_cstr(line, "[Object: null prototype]");
  } else if (label && label->len) {
    put_str(line, label);
  }
  if (pending_exception != TSV_HOLE)
    return depth;
  if (error_stack && depth > options->depth_limit) {
    // Node returns the formatted stack when no keys remain, and otherwise
    // the bracketed constructor name in place of the stack.
    uint32_t count;
    tsinspect_entry *entries =
        inspect_entries(obj, options->show_hidden, &count);
    if (!options->show_hidden)
      count = inspect_error_entries(value, stack_text, entries, count);
    free(entries);
    if (!count || pending_exception != TSV_HOLE)
      return depth;
    line->len = start;
    if (error_constructor)
      put_unit(line, '[');
    put_inspect_prefix(line, error_constructor, error_tag,
                       inspect_error_suffix());
    if (error_constructor)
      put_unit(line, ']');
    return depth - 1;
  }
  if (function && depth > options->depth_limit) {
    // Node prints the base when no keys remain and otherwise the bracketed
    // constructor name.
    uint32_t count;
    free(inspect_entries(obj, options->show_hidden, &count));
    if (!count || pending_exception != TSV_HOLE)
      return depth;
    line->len = start;
    put_unit(line, '[');
    put_str(line, label ? label : ascii("Object"));
    put_unit(line, ']');
    return depth - 1;
  }
  if (depth > options->depth_limit &&
      (!table || table->count || obj->properties.count)) {
    if (class || regexp)
      return depth - 1;
    if (wrapped)
      return depth;
    if (line->len == start)
      put_cstr(line, array ? "[Array]" : "[Object]");
    else if (!null_proto && !obj->properties.arguments) {
      put_unit(line, ']');
      put_unit(line, '[');
      memmove(line->units + start + 1, line->units + start,
              (line->len - start - 1) * sizeof *line->units);
      line->units[start] = '[';
    }
    return depth - 1;
  }
  uint32_t count;
  tsinspect_entry *entries = inspect_entries(obj, options->show_hidden, &count);
  if (stack_text && !options->show_hidden)
    count = inspect_error_entries(value, stack_text, entries, count);
  if (wrapped && is_str(obj->wrapped)) {
    uint32_t used = 0, length = as_str(obj->wrapped)->len;
    for (uint32_t i = 0; i < count; i++)
      if (entries[i].property.index >= length)
        entries[used++] = entries[i];
    count = used;
  }
  if ((class || function || wrapped || regexp || date || error_stack) &&
      !count) {
    free(entries);
    return depth;
  }
  tsinspect_collection collection_format = {0};
  if (table && (table->count || count) &&
      !open_inspect_collection(&collection_format, value, map, null_proto)) {
    free(entries);
    return depth;
  }
  if (line->len != start)
    put_unit(line, ' ');
  put_unit(line, array ? '[' : '{');
  size_t opening = line->len - start;
  size_t content = line->len;
  size_t capacity = count;
  size_t *ends = count ? xrealloc(NULL, count * sizeof *ends) : NULL;
  bool child_multiline = false, numeric = true;
  size_t flat = opening + indent + 10;
  unsigned max_depth = depth;
  size_t written = 0;
  for (uint32_t property = 0;;) {
    tsv key = TSV_UNDEFINED, payload = TSV_UNDEFINED;
    tsinspect_collection_entry item =
        inspect_collection_step(&collection_format, map, &key, &payload);
    if (pending_exception != TSV_HOLE)
      break;
    if (item == INSPECT_COLLECTION_DONE && !weak && property == count)
      break;
    if (written)
      put_unit(line, ',');
    put_indent(line, indent + 2);
    size_t begin = line->len;
    if (weak) {
      put_cstr(line, "<items unknown>");
      weak = false;
    } else if (item == INSPECT_COLLECTION_ITEM) {
      inspect_child(line, key, options, &frame, depth, &max_depth);
      if (map && pending_exception == TSV_HOLE) {
        put_cstr(line, " => ");
        inspect_child(line, payload, options, &frame, depth, &max_depth);
      }
    } else if (item == INSPECT_COLLECTION_REMAINING) {
      put_cstr(line, "... ");
      put_number_raw(line, to_d(key));
      put_cstr(line, to_d(key) == 1 ? " more item" : " more items");
    } else {
      tsinspect_entry *entry = &entries[property++];
      uint64_t slot =
          table ? own_slot(obj, entry->property.key) : entry->property.slot;
      if (slot == MISSING_SLOT) {
        type_error("Cannot read properties of undefined (reading 'value')");
        break;
      }
      bool binary = RT_LINKED(TSLLVM_LINK_BINARY) && entry->kind;
      uint8_t flags = entry->omitted || binary ? 0 : slot_flags(obj, slot);
      if (binary) {
        numeric = false;
        if (entry->kind == INSPECT_BINARY_BYTES) {
          put_buffer_contents(line, (tsbuffer *)obj);
        } else {
          tsv child = inspect_binary_slot(line, obj, entry->kind);
          inspect_child(line, child, options, &frame, depth, &max_depth);
        }
      } else if (entry->omitted) {
        put_cstr(line, entry->remaining ? "... " : "<");
        put_number_raw(line, entry->omitted);
        put_cstr(line, entry->remaining ? " more item" : " empty item");
        if (entry->omitted != 1)
          put_unit(line, 's');
        if (!entry->remaining)
          put_unit(line, '>');
        numeric &= entry->remaining;
      } else {
        if (!array || entry->property.index == UINT32_MAX) {
          put_identifier(line, entry->property.key, flags & ENUMERABLE);
          put_cstr(line, ": ");
          numeric = false;
        }
        if ((flags & ACCESSOR) && !obj->properties.module_namespace) {
          tsaccessor *pair =
              (tsaccessor *)(uintptr_t)obj->properties.slots[slot];
          put_cstr(line, pair->get == TSV_UNDEFINED   ? "[Setter]"
                         : pair->set == TSV_UNDEFINED ? "[Getter]"
                                                      : "[Getter/Setter]");
          numeric = false;
        } else {
          tsv child = get_own(obj, slot, value);
          numeric &= is_num(child) || (typed && is_bigint(child));
          if (child == TSV_EXCEPTION && obj->properties.module_namespace) {
            tsllvm_rt_take_exception();
            put_cstr(line, "<uninitialized>");
          } else {
            inspect_child(line, child, options, &frame, depth, &max_depth);
          }
        }
      }
    }
    if (pending_exception != TSV_HOLE)
      break;
    for (size_t j = begin; j < line->len; j++)
      child_multiline |= line->units[j] == '\n';
    if (written == capacity) {
      capacity = capacity ? capacity * 2 : 8;
      ends = xrealloc(ends, capacity * sizeof *ends);
    }
    ends[written++] = line->len;
    flat += line->len - begin + 2;
  }
  if (pending_exception != TSV_HOLE) {
    if (collection_format.active)
      iterator_close_throw(&collection_format.record);
    free(ends);
    free(entries);
    return depth;
  }
  size_t prefix = 0;
  if (frame.id) {
    char id[40];
    prefix = (size_t)snprintf(id, sizeof id, "<ref *%u> ", frame.id);
    put_ascii(line, id, prefix);
    line->len -= prefix;
    memmove(line->units + start + prefix, line->units + start,
            (line->len - start) * sizeof *line->units);
    for (size_t i = 0; i < prefix; i++)
      line->units[start + i] = (uint8_t)id[i];
    line->len += prefix;
    content += prefix;
    for (size_t i = 0; i < written; i++)
      ends[i] += prefix;
  }
  if (written) {
    if (array && !child_multiline &&
        group_inspect_array(line, ends, written, content, indent, options,
                            numeric)) {
      put_indent(line, indent);
    } else if (!options->expand_properties && !child_multiline &&
               max_depth - depth < options->compact &&
               flat + prefix <= options->break_length) {
      size_t out = content;
      size_t begin = content + indent + 3;
      for (size_t i = 0; i < written; i++) {
        if (i)
          line->units[out++] = ',';
        line->units[out++] = ' ';
        size_t end = ends[i];
        memmove(line->units + out, line->units + begin,
                (end - begin) * sizeof *line->units);
        out += end - begin;
        begin = end + indent + 4;
      }
      line->len = out;
      put_unit(line, ' ');
    } else {
      put_indent(line, indent);
    }
  }
  put_unit(line, array ? ']' : '}');
  free(ends);
  free(entries);
  return max_depth;
}

static void put_inspect_object(console_line *line, tsv value, unsigned depth,
                               unsigned compact, unsigned break_length,
                               bool show_hidden) {
  tsinspect_options options = {.depth_limit = depth,
                               .compact = compact,
                               .break_length = break_length,
                               .show_hidden = show_hidden,
                               .show_proxy = show_hidden,
                               .error_stacks = true};
  inspect_object(line, value, &options, NULL, 0);
}

// Node v26.13.1 util.inspect options that the inspector implements.
static unsigned node_inspect_number(tsv input, unsigned fallback) {
  if (input == TSV_NULL)
    return UINT32_MAX;
  if (!is_num(input))
    return fallback;
  double number = to_d(input);
  return number >= UINT32_MAX ? UINT32_MAX
         : number >= 0        ? (unsigned)number
                              : fallback;
}

static bool node_inspection_options(tsv value, tsv legacy_depth,
                                    tsinspect_options *options, bool *custom) {
  *options = (tsinspect_options){
      .depth_limit = 2, .compact = 3, .break_length = 80, .error_stacks = true};
  *custom = true;
  if (value == TSV_TRUE || value == TSV_FALSE) {
    options->show_hidden = value == TSV_TRUE;
    options->depth_limit = node_inspect_number(legacy_depth, 2);
    return true;
  }
  if (!is_object(value))
    return true;
  static const char *const keys[] = {"depth",       "compact",
                                     "breakLength", "showHidden",
                                     "showProxy",   "customInspect"};
  tsv values[6];
  for (unsigned i = 0; i < 6; ++i) {
    values[i] = get_property(value, ascii(keys[i]));
    if (values[i] == TSV_EXCEPTION)
      return false;
  }
  options->depth_limit = node_inspect_number(values[0], options->depth_limit);
  options->compact = values[1] == TSV_FALSE
                         ? 0
                         : node_inspect_number(values[1], options->compact);
  options->break_length = node_inspect_number(values[2], options->break_length);
  options->show_hidden = truthy(values[3]);
  options->show_proxy = truthy(values[4]);
  *custom = values[5] == TSV_UNDEFINED || truthy(values[5]);
  return true;
}
