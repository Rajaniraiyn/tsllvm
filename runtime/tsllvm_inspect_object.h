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
  bool null_proto =
      obj->properties.prototype == TSV_NULL && value != object_prototype;
  tsstr *label = class || null_proto ? NULL : constructor_label(value);
  unsigned indent = depth * 2;
  size_t start = line->len;
  if (class)
    put_class_label(line, value);
  else if (obj->properties.module_namespace)
    put_cstr(line, "[Module: null prototype]");
  else if (null_proto)
    put_cstr(line, "[Object: null prototype]");
  else if (obj->properties.arguments)
    put_cstr(line, "[Arguments]");
  else if (label && label->len)
    put_str(line, label);
  if (pending_exception != TSV_HOLE)
    return depth;
  if (depth > options->depth_limit) {
    if (class)
      return depth - 1;
    if (line->len == start)
      put_cstr(line, "[Object]");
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
  tsorderedkey *keys = ordered_keys(obj, !options->show_hidden, &count);
  if (class && !count) {
    free(keys);
    return depth;
  }
  if (line->len != start)
    put_unit(line, ' ');
  put_unit(line, '{');
  size_t opening = line->len - start;
  size_t content = line->len;
  size_t *ends = count ? xrealloc(NULL, count * sizeof *ends) : NULL;
  bool child_multiline = false;
  size_t flat = opening + indent + 10 + 2 * (size_t)count;
  unsigned max_depth = depth;
  for (uint32_t i = 0; i < count; i++) {
    if (i)
      put_unit(line, ',');
    put_indent(line, indent + 2);
    size_t begin = line->len;
    uint32_t slot = keys[i].slot;
    uint8_t flags = fields_of(obj)[slot].flags;
    put_identifier(line, keys[i].key, flags & ENUMERABLE);
    put_cstr(line, ": ");
    if ((flags & ACCESSOR) && !obj->properties.module_namespace) {
      tsaccessor *pair = (tsaccessor *)(uintptr_t)obj->properties.slots[slot];
      put_cstr(line, pair->get == TSV_UNDEFINED   ? "[Setter]"
                     : pair->set == TSV_UNDEFINED ? "[Getter]"
                                                  : "[Getter/Setter]");
    } else {
      tsv child = get_own(obj, slot, value);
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
    if (pending_exception != TSV_HOLE) {
      free(ends);
      free(keys);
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
  }
  if (count) {
    if (!child_multiline && max_depth - depth < options->compact &&
        flat + prefix <= options->break_length) {
      size_t out = content;
      size_t begin = content + indent + 3;
      for (uint32_t i = 0; i < count; i++) {
        if (i)
          line->units[out++] = ',';
        line->units[out++] = ' ';
        size_t end = ends[i] + prefix;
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
  put_unit(line, '}');
  free(ends);
  free(keys);
  return max_depth;
}

static void put_inspect_object(console_line *line, tsv value, unsigned depth,
                               unsigned compact, unsigned break_length,
                               bool show_hidden) {
  tsinspect_options options = {0, depth, compact, break_length, show_hidden};
  inspect_object(line, value, &options, NULL, 0);
}
