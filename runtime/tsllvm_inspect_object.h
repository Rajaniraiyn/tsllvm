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
} tsinspect_options;

static void put_inspect(console_line *line, tsv value);

static void put_indent(console_line *line, unsigned n) {
  put_unit(line, '\n');
  for (unsigned i = 0; i < n; i++)
    put_unit(line, ' ');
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
  } else if (obj->header.kind == TSV_HEAP_BUFFER) {
    entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_BINARY_BYTES};
    entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_BINARY_LENGTH};
  } else if (obj->header.kind == TSV_HEAP_DATA_VIEW) {
    entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_BINARY_LENGTH};
    entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_BINARY_OFFSET};
    entries[(*count)++] = (tsinspect_entry){.kind = INSPECT_BINARY_BUFFER};
  }
  for (; i < keys_count; i++)
    entries[(*count)++] = (tsinspect_entry){.property = keys[i]};
  free(keys);
  return entries;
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
    return from_d(binary_elements[view->type].size);
  if (kind == INSPECT_ELEMENT_COUNT)
    return from_d((double)typed_array_length(view));
  uint64_t length;
  bool valid = view_byte_length(view, &length);
  if (kind == INSPECT_BINARY_OFFSET)
    return valid ? from_d((double)view->offset) : TSV_UNDEFINED;
  return from_d(
      !valid ? 0
      : is_typed_array(obj)
          ? (double)(length - length % binary_elements[view->type].size)
          : (double)length);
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
  tsinspect_frame frame = {parent, value, 0};
  tsobject *obj = as_object(value);
  bool class = is_function(value) && as_function(value)->class;
  bool typed = is_typed_array(obj);
  bool array = is_array(value) || typed;
  bool data_view = obj->header.kind == TSV_HEAP_DATA_VIEW;
  bool buffer = obj->header.kind == TSV_HEAP_BUFFER;
  bool null_proto =
      obj->properties.prototype == TSV_NULL && value != object_prototype;
  bool regexp =
      is_regexp(value) && (null_proto || inherits_regexp_prototype(value));
  bool wrapped = obj->has_wrapped && value != builtin_StringPrototype &&
                 value != builtin_NumberPrototype &&
                 value != builtin_BooleanPrototype;
  tsstr *label =
      class || null_proto || wrapped ? NULL : constructor_label(value);
  unsigned indent = depth * 2;
  size_t start = line->len;
  if (class) {
    put_class_label(line, value);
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
  } else if (null_proto) {
    put_cstr(line, "[Object: null prototype]");
  } else if (obj->properties.arguments) {
    put_cstr(line, "[Arguments]");
  } else if (label && label->len) {
    put_str(line, label);
  }
  if (pending_exception != TSV_HOLE)
    return depth;
  if (depth > options->depth_limit) {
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
  if (wrapped && is_str(obj->wrapped)) {
    uint32_t used = 0, length = as_str(obj->wrapped)->len;
    for (uint32_t i = 0; i < count; i++)
      if (entries[i].property.index >= length)
        entries[used++] = entries[i];
    count = used;
  }
  if ((class || wrapped || regexp) && !count) {
    free(entries);
    return depth;
  }
  if (line->len != start)
    put_unit(line, ' ');
  put_unit(line, array ? '[' : '{');
  size_t opening = line->len - start;
  size_t content = line->len;
  size_t *ends = count ? xrealloc(NULL, count * sizeof *ends) : NULL;
  bool child_multiline = false, numeric = true;
  size_t flat = opening + indent + 10 + 2 * (size_t)count;
  unsigned max_depth = depth;
  for (uint32_t i = 0; i < count; i++) {
    if (i)
      put_unit(line, ',');
    put_indent(line, indent + 2);
    size_t begin = line->len;
    tsinspect_entry *entry = &entries[i];
    uint64_t slot = entry->property.slot;
    uint8_t flags = entry->omitted || entry->kind ? 0 : slot_flags(obj, slot);
    if (entry->kind) {
      numeric = false;
      if (entry->kind == INSPECT_BINARY_BYTES) {
        put_buffer_contents(line, (tsbuffer *)obj);
      } else {
        tsv child = inspect_binary_slot(line, obj, entry->kind);
        if (entry->kind == INSPECT_BINARY_BUFFER) {
          unsigned child_depth =
              inspect_object(line, child, options, &frame, depth + 1);
          if (child_depth > max_depth)
            max_depth = child_depth;
        } else {
          put_inspect(line, child);
        }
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
        tsaccessor *pair = (tsaccessor *)(uintptr_t)obj->properties.slots[slot];
        put_cstr(line, pair->get == TSV_UNDEFINED   ? "[Setter]"
                       : pair->set == TSV_UNDEFINED ? "[Getter]"
                                                    : "[Getter/Setter]");
        numeric = false;
      } else {
        tsv child = get_own(obj, slot, value);
        numeric &= is_num(child) || is_bigint(child);
        if (child == TSV_EXCEPTION && obj->properties.module_namespace) {
          tsllvm_rt_take_exception();
          put_cstr(line, "<uninitialized>");
        } else if (is_plain_object(child) ||
                   (is_function(child) && as_function(child)->class)) {
          unsigned child_depth =
              inspect_object(line, child, options, &frame, depth + 1);
          if (child_depth > max_depth)
            max_depth = child_depth;
        } else if (is_str(child)) {
          put_inspect_string_at_indent(line, as_str(child), indent + 2,
                                       options->break_length);
        } else {
          put_inspect(line, child);
        }
      }
    }
    if (pending_exception != TSV_HOLE) {
      free(ends);
      free(entries);
      return depth;
    }
    for (size_t j = begin; j < line->len; j++)
      child_multiline |= line->units[j] == '\n';
    ends[i] = line->len;
    flat += line->len - begin;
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
    for (uint32_t i = 0; i < count; i++)
      ends[i] += prefix;
  }
  if (count) {
    if (array && !child_multiline &&
        group_inspect_array(line, ends, count, content, indent, options,
                            numeric)) {
      put_indent(line, indent);
    } else if (!child_multiline && max_depth - depth < options->compact &&
               flat + prefix <= options->break_length) {
      size_t out = content;
      size_t begin = content + indent + 3;
      for (uint32_t i = 0; i < count; i++) {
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
  tsinspect_options options = {0, depth, compact, break_length, show_hidden};
  inspect_object(line, value, &options, NULL, 0);
}
