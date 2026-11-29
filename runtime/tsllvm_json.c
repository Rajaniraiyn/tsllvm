// Included after the UTF-16 output buffer and QuoteJSONString helpers.
STATIC_STR(key_to_json, "toJSON")

typedef struct json_ancestor {
  tsv value;
  const struct json_ancestor *parent;
} json_ancestor;

typedef struct {
  console_line *line;
  tsv replacer;
  tsstr **keys;
  size_t key_count, key_capacity;
  bool key_list;
  tsstr *gap;
} json_writer;

static tsv json_property(json_writer *writer, tsv holder, tsstr *key) {
  tsv value = get_property(holder, key);
  tsv argument = from_str(key);
  if (is_object(value) || is_bigint(value)) {
    tsv method = get_property(value, key_to_json());
    if (method == TSV_EXCEPTION)
      return method;
    if (is_function(method))
      value =
          as_function(method)->code(method, value, &argument, 1, TSV_UNDEFINED);
  }
  if (value == TSV_EXCEPTION)
    return value;
  if (is_function(writer->replacer)) {
    tsv args[] = {argument, value};
    value = as_function(writer->replacer)
                ->code(writer->replacer, holder, args, 2, TSV_UNDEFINED);
  }
  if (is_bigint(value))
    return big_error("TypeError", "Do not know how to serialize a BigInt");
  return is_function(value) ? TSV_UNDEFINED : value;
}

static void json_indent(json_writer *writer, unsigned depth) {
  if (!writer->gap || !writer->gap->len)
    return;
  put_unit(writer->line, '\n');
  for (unsigned level = 0; level < depth; level++)
    put_str(writer->line, writer->gap);
}

static bool json_write(json_writer *writer, tsv value, unsigned depth,
                       const json_ancestor *parents) {
  console_line *line = writer->line;
  if (!is_object(value)) {
    put_json(line, value == TSV_UNDEFINED ? TSV_NULL : value);
    return true;
  }
  for (const json_ancestor *p = parents; p; p = p->parent) {
    if (p->value == value) {
      type_error("Converting circular structure to JSON");
      return false;
    }
  }
  json_ancestor current = {value, parents};
  bool array = is_array(value);
  uint32_t own_count = 0;
  tsorderedkey *keys = array || writer->key_list
                           ? NULL
                           : ordered_keys(as_object(value), true, &own_count);
  uint64_t count = array              ? ((tsarray *)as_object(value))->length
                   : writer->key_list ? writer->key_count
                                      : own_count;
  bool nonempty = false;
  put_unit(line, array ? '[' : '{');
  for (uint64_t i = 0; i < count; i++) {
    tsstr *key = array              ? num_to_str((double)i)
                 : writer->key_list ? writer->keys[i]
                                    : keys[i].key;
    tsv item = json_property(writer, value, key);
    if (item == TSV_EXCEPTION) {
      free(keys);
      return false;
    }
    if (!array && item == TSV_UNDEFINED)
      continue;
    if (nonempty)
      put_unit(line, ',');
    nonempty = true;
    json_indent(writer, depth + 1);
    if (!array) {
      put_json(line, from_str(key));
      put_unit(line, ':');
      if (writer->gap && writer->gap->len)
        put_unit(line, ' ');
    }
    if (!json_write(writer, item, depth + 1, &current)) {
      free(keys);
      return false;
    }
  }
  free(keys);
  if (nonempty)
    json_indent(writer, depth);
  put_unit(line, array ? ']' : '}');
  return true;
}

static bool json_keys(json_writer *writer, tsv replacer) {
  if (!is_array(replacer))
    return true;
  writer->key_list = true;
  uint32_t length = ((tsarray *)as_object(replacer))->length;
  for (uint32_t i = 0; i < length; i++) {
    tsv item = get_property(replacer, num_to_str(i));
    if (item == TSV_EXCEPTION)
      return false;
    if (!(is_str(item) || is_num(item)))
      continue;
    tsstr *key = to_string(item);
    size_t j = 0;
    while (j < writer->key_count && !str_eq(key, writer->keys[j]))
      j++;
    if (j != writer->key_count)
      continue;
    if (j == writer->key_capacity) {
      writer->key_capacity = j ? 2 * j : 8;
      writer->keys =
          xrealloc(writer->keys, writer->key_capacity * sizeof *writer->keys);
    }
    writer->keys[writer->key_count++] = key;
  }
  return true;
}

static tsstr *json_gap(tsv value) {
  if (is_num(value)) {
    int count = (int)fmin(fmax(to_d(value), 0), 10);
    return str_from_ascii("          ", count);
  }
  if (is_str(value)) {
    tsstr *text = as_str(value);
    if (text->len <= 10)
      return text;
    tsstr *prefix = str_alloc(10);
    memcpy(prefix->units, text->units, 10 * sizeof *prefix->units);
    return prefix;
  }
  return NULL;
}

static tsv json_stringify(tsv self __attribute__((unused)),
                          tsv receiver __attribute__((unused)), const tsv *args,
                          uint64_t n, tsv new_target __attribute__((unused))) {
  CONSOLE_LINE(line);
  json_writer writer = {.line = &line, .replacer = tsllvm_rt_arg(args, n, 1)};
  if (!json_keys(&writer, writer.replacer)) {
    free(writer.keys);
    return TSV_EXCEPTION;
  }
  writer.gap = json_gap(tsllvm_rt_arg(args, n, 2));
  tsv root = tsllvm_rt_object_new();
  define(as_object(root), empty_string(), tsllvm_rt_arg(args, n, 0),
         DATA_PROPERTY);
  tsv result = json_property(&writer, root, empty_string());
  if (result != TSV_EXCEPTION && result != TSV_UNDEFINED) {
    if (!json_write(&writer, result, 0, NULL)) {
      result = TSV_EXCEPTION;
    } else if (line.len > (1u << 29) - 24) {
      result = big_error("RangeError", "Invalid string length");
    } else {
      tsstr *text = str_alloc((uint32_t)line.len);
      memcpy(text->units, line.units, line.len * sizeof *line.units);
      result = from_str(text);
    }
  }
  free(writer.keys);
  dispose_line(&line);
  return result;
}

tsv tsllvm_rt_json_object(void) {
  static tsv object;
  static tsnative_method stringify = {"stringify", 3, json_stringify, 0};
  if (!object) {
    object = tsllvm_rt_object_new();
    define(as_object(object), ascii(stringify.name), (uintptr_t)&stringify,
           WRITABLE | CONFIGURABLE | NATIVE_PROPERTY);
  }
  return object;
}
