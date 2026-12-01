// Included after tsllvm_json.c in the runtime translation unit.
typedef struct {
  tsv value;
  tsstr *key;
  tsorderedkey *keys;
  uint32_t cursor, count, next_in_bucket;
  bool element, array, written;
} json_ancestor;

typedef struct {
  tsstr_builder out;
  tsv replacer;
  tsstr **properties;
  uint32_t property_count, property_capacity;
  bool has_property_list;
  uint16_t gap[10];
  uint32_t gap_length;
  json_ancestor *ancestors;
  uint32_t depth, ancestor_capacity;
  uint32_t *buckets, bucket_capacity;
  bool stack_limited;
} json_writer;

static void json_write_string(tsstr_builder *out, tsstr *text) {
  str_builder_append(out, text->units, text->len);
}

static void json_quote(tsstr_builder *out, tsstr *text) {
  static const char hex[] = "0123456789abcdef";
  json_unit(out, '"');
  for (uint32_t i = 0; i < text->len; i++) {
    uint16_t c = text->units[i];
    switch (c) {
    case '"':
      json_ascii(out, "\\\"");
      continue;
    case '\\':
      json_ascii(out, "\\\\");
      continue;
    case '\b':
      json_ascii(out, "\\b");
      continue;
    case '\f':
      json_ascii(out, "\\f");
      continue;
    case '\n':
      json_ascii(out, "\\n");
      continue;
    case '\r':
      json_ascii(out, "\\r");
      continue;
    case '\t':
      json_ascii(out, "\\t");
      continue;
    }
    if (c < 0x20 || is_lone_surrogate(text->units, text->len, i)) {
      uint16_t escaped[] = {
          '\\',       'u', hex[c >> 12], hex[(c >> 8) & 15], hex[(c >> 4) & 15],
          hex[c & 15]};
      str_builder_append(out, escaped, sizeof escaped / sizeof *escaped);
    } else {
      json_unit(out, c);
    }
  }
  json_unit(out, '"');
}

static void json_newline(json_writer *writer, uint32_t depth) {
  if (!writer->gap_length)
    return;
  json_unit(&writer->out, '\n');
  for (uint32_t i = 0; i < depth; i++)
    str_builder_append(&writer->out, writer->gap, writer->gap_length);
}

static bool json_read_replacer(json_writer *writer, tsv replacer) {
  if (is_function(replacer)) {
    writer->replacer = replacer;
    return true;
  }
  tsv array = is_array_exotic(replacer, "IsArray");
  if (array != TSV_TRUE)
    return array == TSV_FALSE;
  writer->has_property_list = true;
  uint64_t count;
  if (!array_length_of(replacer, &count, NULL))
    return false;
  for (uint64_t i = 0; i < count; i++) {
    tsv value = get_property(replacer, num_to_str(i));
    if (value == TSV_EXCEPTION)
      return false;
    tsv primitive = unbox(value);
    if (!(is_str(primitive) || is_num(primitive)))
      continue;
    tsstr *key = to_string(value);
    if (!key)
      return false;
    uint32_t j = 0;
    while (j < writer->property_count && !str_eq(writer->properties[j], key))
      j++;
    if (j < writer->property_count)
      continue;
    if (writer->property_count == writer->property_capacity)
      writer->properties =
          json_grow(writer->properties, &writer->property_capacity,
                    sizeof *writer->properties);
    writer->properties[writer->property_count++] = key;
  }
  return true;
}

static bool json_read_gap(json_writer *writer, tsv space) {
  tsv primitive = unbox(space);
  if (is_num(primitive)) {
    tsv numeric = tsllvm_rt_unary_plus(space);
    if (numeric == TSV_EXCEPTION)
      return false;
    double width = to_d(numeric);
    writer->gap_length = width > 0 ? (uint32_t)fmin(width, 10) : 0;
    for (uint32_t i = 0; i < writer->gap_length; i++)
      writer->gap[i] = ' ';
  } else if (is_str(primitive)) {
    tsstr *text = to_string(space);
    if (!text)
      return false;
    writer->gap_length = text->len > 10 ? 10 : text->len;
    memcpy(writer->gap, text->units, writer->gap_length * sizeof *writer->gap);
  }
  return true;
}

static tsv json_transform(json_writer *writer, tsv holder, tsstr *key,
                          tsv value) {
  if (value == TSV_EXCEPTION)
    return value;
  if (is_object(value) || is_bigint(value)) {
    tsv method = get_property(value, json_to_json_key());
    if (method == TSV_EXCEPTION)
      return method;
    if (is_function(method)) {
      writer->stack_limited = true;
      tsv argument = from_str(key);
      value = enter_callable(method, value, &argument, 1, TSV_UNDEFINED);
      if (value == TSV_EXCEPTION)
        return value;
    }
  }
  if (writer->replacer) {
    tsv args[] = {from_str(key), value};
    tsv fn = writer->replacer;
    value = enter_callable(fn, holder, args, 2, TSV_UNDEFINED);
    if (value == TSV_EXCEPTION)
      return value;
  }
  if (!is_object(value))
    return value;
  tsv primitive = unbox(value);
  if (is_num(primitive))
    return tsllvm_rt_unary_plus(value);
  if (is_str(primitive))
    return tsllvm_rt_unary_tostring(value);
  if (primitive == TSV_TRUE || primitive == TSV_FALSE || is_bigint(primitive))
    return primitive;
  return value;
}

static bool json_omitted(tsv value) {
  return value == TSV_UNDEFINED || is_symbol(value) || is_function(value);
}

static void json_print_capped(tsstr_builder *out, tsstr *text) {
  str_builder_append(out, text->units, text->len < 1000 ? text->len : 1000);
}

static void json_cycle_key(tsstr_builder *out, tsstr *key, bool element) {
  if (element) {
    json_ascii(out, "index ");
    json_write_string(out, key);
  } else if (!key->len) {
    json_ascii(out, "<anonymous>");
  } else {
    json_ascii(out, "property '");
    json_print_capped(out, key);
    json_unit(out, '\'');
  }
}

// V8 consults data properties when describing the constructor, without
// invoking either a constructor or a Symbol.toStringTag accessor.
static tsv json_diagnostic_data(tsv value, tsstr *key) {
  tsobject *obj = as_object(value);
  uint64_t slot = own_slot(obj, key);
  return slot == MISSING_SLOT || (slot_flags(obj, slot) & ACCESSOR)
             ? TSV_UNDEFINED
             : get_own(obj, slot, value);
}

static tsstr *json_cycle_name(tsv value) {
  if (is_array(value))
    return ascii("Array");
  for (tsv current = value; is_object(current);
       current = as_object(current)->properties.prototype) {
    tsv tag = json_diagnostic_data(current, well_known_toStringTag());
    if (is_str(tag))
      return as_str(tag);
    if (current == value)
      continue;
    tsv constructor = json_diagnostic_data(current, key_constructor());
    if (is_function(constructor)) {
      tsv name = as_function(constructor)->name;
      if (is_str(name) && as_str(name)->len)
        return as_str(name);
    }
  }
  return ascii("Object");
}

static void json_cycle_constructor(tsstr_builder *out, tsv value) {
  json_unit(out, '\'');
  json_print_capped(out, json_cycle_name(value));
  json_unit(out, '\'');
}

static void json_cycle_error(json_writer *writer, uint32_t start, tsstr *key,
                             bool element) {
  tsstr_builder message = {0};
  json_ascii(&message, "Converting circular structure to JSON\n"
                       "    --> starting at object with constructor ");
  json_cycle_constructor(&message, writer->ancestors[start].value);
  for (uint32_t i = start + 1; i < writer->depth; i++) {
    if (i == start + 3 && i + 1 < writer->depth) {
      json_ascii(&message, "\n    |     ...");
      i = writer->depth - 1;
    }
    json_ancestor ancestor = writer->ancestors[i];
    json_ascii(&message, "\n    |     ");
    json_cycle_key(&message, ancestor.key, ancestor.element);
    json_ascii(&message, " -> object with constructor ");
    json_cycle_constructor(&message, ancestor.value);
  }
  json_ascii(&message, "\n    --- ");
  json_cycle_key(&message, key, element);
  json_ascii(&message, " closes the circle");
  json_error(TYPE_ERROR, &message);
}

static uint32_t json_bucket(tsv value, uint32_t capacity) {
  uint64_t hash = (value ^ (value >> 33)) * UINT64_C(0xff51afd7ed558ccd);
  return (uint32_t)(hash ^ (hash >> 33)) & (capacity - 1);
}

static void json_index_ancestor(json_writer *writer, uint32_t index) {
  json_ancestor *entry = &writer->ancestors[index];
  uint32_t bucket = json_bucket(entry->value, writer->bucket_capacity);
  entry->next_in_bucket = writer->buckets[bucket];
  writer->buckets[bucket] = index + 1;
}

static void json_grow_buckets(json_writer *writer) {
  writer->buckets = json_grow(writer->buckets, &writer->bucket_capacity,
                              sizeof *writer->buckets);
  memset(writer->buckets, 0, writer->bucket_capacity * sizeof *writer->buckets);
  for (uint32_t i = 0; i < writer->depth; i++)
    json_index_ancestor(writer, i);
}

static bool json_push_container(json_writer *writer, tsv value, tsstr *key,
                                bool element) {
  if (writer->depth == writer->bucket_capacity / 2)
    json_grow_buckets(writer);
  uint32_t bucket = json_bucket(value, writer->bucket_capacity);
  for (uint32_t i = writer->buckets[bucket]; i;
       i = writer->ancestors[i - 1].next_in_bucket) {
    if (writer->ancestors[i - 1].value == value) {
      json_cycle_error(writer, i - 1, key, element);
      return false;
    }
  }
  if (writer->stack_limited && !json_check_depth(writer->depth))
    return false;
  if (writer->depth == writer->ancestor_capacity)
    writer->ancestors = json_grow(writer->ancestors, &writer->ancestor_capacity,
                                  sizeof *writer->ancestors);
  json_ancestor *frame = &writer->ancestors[writer->depth];
  tsv array = is_array_exotic(value, "IsArray");
  if (array == TSV_EXCEPTION)
    return false;
  *frame = (json_ancestor){.value = value,
                           .key = key,
                           .element = element,
                           .array = array == TSV_TRUE};
  if (frame->array) {
    uint64_t length;
    if (!array_length_of(value, &length, NULL))
      return false;
    if (length > UINT32_MAX) {
      invalid_array_length();
      return false;
    }
    frame->count = (uint32_t)length;
  } else if (writer->has_property_list) {
    frame->count = writer->property_count;
  } else {
    tskeylist list;
    if (!enumerable_string_keys(value, &list))
      return false;
    frame->keys = list.keys;
    frame->count = list.count;
  }
  json_index_ancestor(writer, writer->depth++);
  json_unit(&writer->out, frame->array ? '[' : '{');
  return true;
}

static void json_pop_container(json_writer *writer) {
  json_ancestor *frame = &writer->ancestors[--writer->depth];
  uint32_t bucket = json_bucket(frame->value, writer->bucket_capacity);
  writer->buckets[bucket] = frame->next_in_bucket;
  free(frame->keys);
  if (frame->written)
    json_newline(writer, writer->depth);
  json_unit(&writer->out, frame->array ? ']' : '}');
}

static bool json_serialize_value(json_writer *writer, tsv value, tsstr *key,
                                 bool element) {
  if (is_bigint(value)) {
    type_error("Do not know how to serialize a BigInt");
    return false;
  }
  if (is_str(value))
    json_quote(&writer->out, as_str(value));
  else if (value == TSV_TRUE)
    json_ascii(&writer->out, "true");
  else if (value == TSV_FALSE)
    json_ascii(&writer->out, "false");
  else if (value == TSV_NULL)
    json_ascii(&writer->out, "null");
  else if (is_num(value)) {
    double d = to_d(value);
    if (!isfinite(d))
      json_ascii(&writer->out, "null");
    else {
      char number[40];
      int count = num_format(d, number);
      for (int i = 0; i < count; i++)
        json_unit(&writer->out, (uint8_t)number[i]);
    }
  } else if (json_is_raw_value(value)) {
    tsv text = get_property(value, json_raw_key());
    json_write_string(&writer->out, as_str(text));
  } else {
    return json_push_container(writer, value, key, element);
  }
  return true;
}

static bool json_serialize(json_writer *writer, tsv value, tsstr *key) {
  if (!json_serialize_value(writer, value, key, false))
    return false;
  while (writer->depth) {
    json_ancestor *frame = &writer->ancestors[writer->depth - 1];
    if (frame->cursor == frame->count) {
      json_pop_container(writer);
      continue;
    }
    uint32_t i = frame->cursor++;
    tsstr *child = frame->array  ? num_to_str(i)
                   : frame->keys ? frame->keys[i].key
                                 : writer->properties[i];
    if (symbol_key(child))
      continue;
    tsv original = get_property_impl(frame->value, child, frame->value, NULL,
                                     false, &writer->stack_limited);
    tsv transformed = json_transform(writer, frame->value, child, original);
    if (transformed == TSV_EXCEPTION)
      return false;
    if (json_omitted(transformed)) {
      if (!frame->array)
        continue;
      transformed = TSV_NULL;
    }
    if (frame->written)
      json_unit(&writer->out, ',');
    frame->written = true;
    json_newline(writer, writer->depth);
    if (!frame->array) {
      json_quote(&writer->out, child);
      json_unit(&writer->out, ':');
      if (writer->gap_length)
        json_unit(&writer->out, ' ');
    }
    if (!json_serialize_value(writer, transformed, child, frame->array))
      return false;
  }
  return true;
}

static tsv json_writer_finish(json_writer *writer, tsv result) {
  for (uint32_t i = 0; i < writer->depth; i++)
    free(writer->ancestors[i].keys);
  free(writer->buckets);
  free(writer->ancestors);
  free(writer->properties);
  free(writer->out.units);
  return result;
}

static tsv json_stringify(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  init_intrinsics();
  json_writer writer = {0};
  tsv result = TSV_EXCEPTION;
  if (json_read_replacer(&writer, tsllvm_rt_arg(args, n, 1)) &&
      json_read_gap(&writer, tsllvm_rt_arg(args, n, 2))) {
    tsv value = tsllvm_rt_arg(args, n, 0);
    tsstr *key = json_root_key();
    tsv holder = TSV_UNDEFINED;
    writer.stack_limited =
        writer.replacer || writer.has_property_list || writer.gap_length;
    if (writer.replacer) {
      holder = object_new(object_prototype, TSV_HEAP_OBJECT);
      define(as_object(holder), key, value, DATA_PROPERTY);
    }
    value = json_transform(&writer, holder, key, value);
    if (value != TSV_EXCEPTION) {
      if (json_omitted(value))
        result = TSV_UNDEFINED;
      else if (json_serialize(&writer, value, key))
        result = str_builder_finish(&writer.out, true);
    }
  }
  return json_writer_finish(&writer, result);
}

// The compiler supplies a fresh literal's own data properties in enumeration
// order. The only lookup that can observe the record is an inherited toJSON,
// so that case materializes it on demand. Each field still runs the shared
// serialization steps, including toJSON on nested values.

static tsv json_stringify_record(const tsv *fields, uint64_t count) {
  init_intrinsics();
  tsobject *prototype = as_object(object_prototype);
  tsstr *method = json_to_json_key();
  if (!json_record_to_json.key && own_slot(prototype, method) == MISSING_SLOT)
    watch_property(prototype, method, &json_record_to_json);
  if (!json_record_to_json.valid) {
    tsv object = object_new(object_prototype, TSV_HEAP_OBJECT);
    for (uint64_t i = 0; i < count; i += 2)
      define(as_object(object), as_str(fields[i]), fields[i + 1],
             DATA_PROPERTY);
    return json_stringify(TSV_UNDEFINED, TSV_UNDEFINED, &object, 1,
                          TSV_UNDEFINED);
  }
  json_writer writer = {0};
  json_unit(&writer.out, '{');
  bool written = false;
  for (uint64_t i = 0; i < count; i += 2) {
    tsstr *key = as_str(fields[i]);
    tsv value = json_transform(&writer, TSV_UNDEFINED, key, fields[i + 1]);
    if (value == TSV_EXCEPTION)
      return json_writer_finish(&writer, value);
    if (json_omitted(value))
      continue;
    if (written)
      json_unit(&writer.out, ',');
    json_quote(&writer.out, key);
    json_unit(&writer.out, ':');
    if (!json_serialize(&writer, value, key))
      return json_writer_finish(&writer, TSV_EXCEPTION);
    written = true;
  }
  json_unit(&writer.out, '}');
  return json_writer_finish(&writer, str_builder_finish(&writer.out, true));
}
