// Included by tsllvm_rt.c after the shared object and conversion operations.
STATIC_STR(json_root_key, "")
STATIC_STR(json_source_key, "source")
STATIC_STR(json_to_json_key, "toJSON")
STATIC_STR(json_raw_key, "rawJSON")

enum { JSON_STRING_LIMIT = (1u << 29) - 24 };

typedef struct {
  uint16_t *units;
  size_t length, capacity;
} json_buffer;

static void json_write(json_buffer *buffer, const uint16_t *units, size_t n) {
  if (!n)
    return;
  size_t length = buffer->length + n;
  if (length > JSON_STRING_LIMIT) {
    buffer->length = JSON_STRING_LIMIT + 1;
    return;
  }
  if (length > buffer->capacity) {
    size_t capacity = buffer->capacity ? buffer->capacity * 2 : 64;
    if (capacity > JSON_STRING_LIMIT)
      capacity = JSON_STRING_LIMIT;
    buffer->capacity = length > capacity ? length : capacity;
    buffer->units =
        xrealloc(buffer->units, buffer->capacity * sizeof *buffer->units);
  }
  memcpy(buffer->units + buffer->length, units, n * sizeof *units);
  buffer->length = length;
}

static void json_unit(json_buffer *buffer, uint16_t unit) {
  json_write(buffer, &unit, 1);
}

static void json_ascii(json_buffer *buffer, const char *text) {
  for (; *text; text++)
    json_unit(buffer, (uint8_t)*text);
}

static tsstr *json_string(const uint16_t *units, uint32_t count) {
  tsstr *result = str_alloc(count);
  if (count)
    memcpy(result->units, units, (size_t)count * sizeof *units);
  return result;
}

static tsv json_finish(json_buffer *buffer) {
  tsv result = TSV_EXCEPTION;
  if (buffer->length <= JSON_STRING_LIMIT)
    result = from_str(json_string(buffer->units, (uint32_t)buffer->length));
  else
    tsllvm_rt_throw_error("RangeError", 10, "Invalid string length", 21);
  free(buffer->units);
  buffer->units = NULL;
  return result;
}

static void json_error(unsigned kind, json_buffer *buffer) {
  tsv message = json_finish(buffer);
  if (message != TSV_EXCEPTION) {
    tsllvm_rt_error_constructor(kind);
    tsllvm_rt_raise(make_error(kind, message, TSV_UNDEFINED));
  }
}

typedef struct {
  tsstr *key;
  uint32_t record;
} json_child;

typedef struct {
  tsv value;
  uint32_t start, end, count, capacity;
  json_child *children;
} json_record;

typedef struct {
  tsv value;
  uint32_t record;
  bool first;
} json_container;

typedef struct {
  tsstr *text;
  uint32_t at;
  bool collect_source;
  json_record *records;
  uint32_t record_count, record_capacity;
  json_container *stack;
  uint32_t depth, stack_capacity;
} json_parser;

static void json_position_error(json_parser *parser, const char *reason) {
  uint32_t line = 1, column = 1;
  for (uint32_t i = 0; i < parser->at; i++) {
    uint16_t c = parser->text->units[i];
    if (c == '\r' || c == '\n') {
      if (c == '\r' && i + 1 < parser->at && parser->text->units[i + 1] == '\n')
        i++;
      line++;
      column = 1;
    } else {
      column++;
    }
  }
  char message[160];
  snprintf(message, sizeof message, "%s at position %u (line %u column %u)",
           reason, parser->at, line, column);
  tsllvm_rt_throw_error("SyntaxError", 11, message, strlen(message));
}

static bool json_peek(json_parser *parser, uint16_t expected) {
  return parser->at < parser->text->len &&
         parser->text->units[parser->at] == expected;
}

static bool json_eat(json_parser *parser, uint16_t expected) {
  if (!json_peek(parser, expected))
    return false;
  parser->at++;
  return true;
}

static void json_skip_space(json_parser *parser) {
  while (json_peek(parser, ' ') || json_peek(parser, '\t') ||
         json_peek(parser, '\n') || json_peek(parser, '\r'))
    parser->at++;
}

static void json_unexpected(json_parser *parser) {
  tsstr *text = parser->text;
  uint32_t at = parser->at, length = text->len;
  if (at == length) {
    static const char message[] = "Unexpected end of JSON input";
    tsllvm_rt_throw_error("SyntaxError", 11, message, sizeof message - 1);
    return;
  }
  if (json_peek(parser, '"')) {
    json_position_error(parser, "Unexpected string in JSON");
    return;
  }
  if (json_peek(parser, '-') ||
      (text->units[at] >= '0' && text->units[at] <= '9')) {
    json_position_error(parser, "Unexpected number in JSON");
    return;
  }
  json_buffer message = {0};
  if (!str_eq(text, ascii("undefined")) && !str_eq(text, ascii("NaN")) &&
      !str_eq(text, ascii("Infinity")) &&
      !str_eq(text, ascii("[object Object]"))) {
    json_ascii(&message, "Unexpected token '");
    json_unit(&message, text->units[at]);
    json_ascii(&message, "', ");
  }
  // V8 displays ten code units of context in each direction for long inputs.
  uint32_t start = 0, end = length;
  if (length > 20) {
    if (at < 10)
      end = at + 10;
    else if (at >= length - 10)
      start = at - 10;
    else {
      start = at - 10;
      end = at + 10;
    }
  }
  if (length > 20 && at >= 10)
    json_ascii(&message, "...");
  json_unit(&message, '"');
  json_write(&message, text->units + start, end - start);
  json_unit(&message, '"');
  if (end < length)
    json_ascii(&message, "...");
  json_ascii(&message, " is not valid JSON");
  json_error(SYNTAX_ERROR, &message);
}

static bool json_string_special(uint16_t c) {
  return c < 0x20 || c == '"' || c == '\\';
}

static const uint16_t *json_string_run(const uint16_t *p, const uint16_t *end) {
  // Block classification follows the scanning approach described in
  // https://github.com/simdjson/simdjson/blob/master/HACKING.md and the
  // unescaped-string fast path in
  // https://github.com/ibireme/yyjson/blob/master/src/yyjson.c. Every load
  // stays inside the UTF-16 buffer, including the scalar tail.
#if defined(__clang__) || defined(__GNUC__)
  typedef uint16_t lanes __attribute__((vector_size(16)));
  while (end - p >= 8) {
    lanes block;
    memcpy(&block, p, sizeof block);
    lanes matches = (block < 0x20) | (block == '"') | (block == '\\');
    uint64_t bits[2];
    memcpy(bits, &matches, sizeof bits);
    if (bits[0] | bits[1])
      break;
    p += 8;
  }
#endif
  while (p < end && !json_string_special(*p))
    p++;
  return p;
}

static tsstr *json_read_string(json_parser *parser) {
  const uint16_t *units = parser->text->units;
  const uint16_t *end = units + parser->text->len;
  const uint16_t *start = units + ++parser->at;
  const uint16_t *p = json_string_run(start, end);
  if (p < end && *p == '"') {
    parser->at = (uint32_t)(p - units + 1);
    return json_string(start, (uint32_t)(p - start));
  }
  json_buffer decoded = {0};
  for (;;) {
    json_write(&decoded, start, (size_t)(p - start));
    parser->at = (uint32_t)(p - units);
    if (p == end) {
      json_position_error(parser, "Unterminated string in JSON");
      break;
    }
    if (*p == '"') {
      parser->at++;
      tsstr *result = json_string(decoded.units, (uint32_t)decoded.length);
      free(decoded.units);
      return result;
    }
    if (*p++ != '\\') {
      json_position_error(parser,
                          "Bad control character in string literal in JSON");
      break;
    }
    parser->at++;
    if (p == end) {
      json_unexpected(parser);
      break;
    }
    uint16_t c = *p++;
    if (c > UINT8_MAX) {
      json_unexpected(parser);
      break;
    }
    switch (c) {
    case '"':
    case '/':
    case '\\':
      break;
    case 'b':
      c = '\b';
      break;
    case 'f':
      c = '\f';
      break;
    case 'n':
      c = '\n';
      break;
    case 'r':
      c = '\r';
      break;
    case 't':
      c = '\t';
      break;
    case 'u':
      c = 0;
      for (unsigned i = 0; i < 4; i++) {
        int digit = p < end ? digit_value(*p) : 16;
        if (digit >= 16) {
          parser->at = (uint32_t)(p - units);
          json_position_error(parser, "Bad Unicode escape in JSON");
          goto invalid;
        }
        c = (uint16_t)(c * 16 + digit);
        p++;
      }
      break;
    default:
      json_position_error(parser, "Bad escaped character in JSON");
      goto invalid;
    }
    json_unit(&decoded, c);
    start = p;
    p = json_string_run(start, end);
  }
invalid:
  free(decoded.units);
  return NULL;
}

static bool json_digit(json_parser *parser) {
  return parser->at < parser->text->len &&
         parser->text->units[parser->at] >= '0' &&
         parser->text->units[parser->at] <= '9';
}

static tsv json_read_number(json_parser *parser) {
  uint32_t start = parser->at;
  if (json_eat(parser, '-') && !json_digit(parser)) {
    json_position_error(parser, "No number after minus sign in JSON");
    return TSV_EXCEPTION;
  }
  if (json_eat(parser, '0')) {
    if (json_digit(parser)) {
      json_unexpected(parser);
      return TSV_EXCEPTION;
    }
  } else {
    do {
      parser->at++;
    } while (json_digit(parser));
  }
  uint32_t integer_end = parser->at;
  if (json_eat(parser, '.')) {
    if (!json_digit(parser)) {
      json_position_error(parser, "Unterminated fractional number in JSON");
      return TSV_EXCEPTION;
    }
    do {
      parser->at++;
    } while (json_digit(parser));
  }
  if (json_eat(parser, 'e') || json_eat(parser, 'E')) {
    if (!json_eat(parser, '+'))
      json_eat(parser, '-');
    if (!json_digit(parser)) {
      json_position_error(parser, "Exponent part is missing a number in JSON");
      return TSV_EXCEPTION;
    }
    do {
      parser->at++;
    } while (json_digit(parser));
  }
  const uint16_t *units = parser->text->units;
  if (integer_end == parser->at && integer_end - start <= 15) {
    bool negative = units[start] == '-';
    uint64_t integer = 0;
    for (uint32_t i = start + negative; i < integer_end; i++)
      integer = integer * 10 + (units[i] - '0');
    return from_d(negative ? -(double)integer : (double)integer);
  }
  return from_d(convert_decimal(units + start, units + parser->at));
}

static tsv json_read_keyword(json_parser *parser, const char *word, tsv value) {
  while (*word) {
    if (!json_eat(parser, (uint8_t)*word++)) {
      json_unexpected(parser);
      return TSV_EXCEPTION;
    }
  }
  return value;
}

static tsv json_read_token(json_parser *parser, bool containers) {
  if (json_digit(parser) || json_peek(parser, '-'))
    return json_read_number(parser);
  if (json_peek(parser, '"')) {
    tsstr *value = json_read_string(parser);
    return value ? from_str(value) : TSV_EXCEPTION;
  }
  if (json_peek(parser, 't'))
    return json_read_keyword(parser, "true", TSV_TRUE);
  if (json_peek(parser, 'f'))
    return json_read_keyword(parser, "false", TSV_FALSE);
  if (json_peek(parser, 'n'))
    return json_read_keyword(parser, "null", TSV_NULL);
  if (containers && json_eat(parser, '{'))
    return object_new(object_prototype, TSV_HEAP_OBJECT);
  if (containers && json_eat(parser, '['))
    return tsllvm_rt_array_new();
  json_unexpected(parser);
  return TSV_EXCEPTION;
}

static void *json_grow(void *entries, uint32_t *capacity, size_t entry_size) {
  *capacity = *capacity ? *capacity * 2 : 8;
  return xrealloc(entries, (size_t)*capacity * entry_size);
}

static int json_child_order(const void *left, const void *right) {
  const json_child *a = left, *b = right;
  int order = str_cmp(a->key, b->key);
  if (order)
    return order;
  return (a->record < b->record) - (a->record > b->record);
}

static tsv json_read_value(json_parser *parser, tsv parent, tsstr *key,
                           uint32_t parent_record) {
  json_skip_space(parser);
  uint32_t start = parser->at;
  tsv value = json_read_token(parser, true);
  if (value == TSV_EXCEPTION)
    return value;

  uint32_t id = 0;
  if (parser->collect_source) {
    if (parser->record_count == parser->record_capacity)
      parser->records = json_grow(parser->records, &parser->record_capacity,
                                  sizeof *parser->records);
    id = parser->record_count++;
    parser->records[id] =
        (json_record){.value = value, .start = start, .end = parser->at};
    if (parent) {
      json_record *record = &parser->records[parent_record];
      if (record->count == record->capacity)
        record->children = json_grow(record->children, &record->capacity,
                                     sizeof *record->children);
      record->children[record->count++] = (json_child){key, id};
    }
  }

  if (parent) {
    if (is_array(parent))
      tsllvm_rt_array_append(parent, value);
    else
      define(as_object(parent), key, value, DATA_PROPERTY);
  }
  if (is_object(value)) {
    if (parser->depth == parser->stack_capacity)
      parser->stack = json_grow(parser->stack, &parser->stack_capacity,
                                sizeof *parser->stack);
    parser->stack[parser->depth++] = (json_container){value, id, true};
  }
  return value;
}

static tsv json_read_document(json_parser *parser) {
  tsv root = json_read_value(parser, 0, NULL, 0);
  if (root == TSV_EXCEPTION)
    return root;
  while (parser->depth) {
    json_container *frame = &parser->stack[parser->depth - 1];
    bool array = is_array(frame->value);
    json_skip_space(parser);
    if (json_eat(parser, array ? ']' : '}')) {
      if (parser->collect_source && !array) {
        json_record *record = &parser->records[frame->record];
        if (record->count > 1)
          qsort(record->children, record->count, sizeof *record->children,
                json_child_order);
      }
      parser->depth--;
      continue;
    }
    if (!frame->first && !json_eat(parser, ',')) {
      json_position_error(
          parser, array ? "Expected ',' or ']' after array element in JSON"
                        : "Expected ',' or '}' after property value in JSON");
      return TSV_EXCEPTION;
    }
    json_skip_space(parser);
    tsstr *key = NULL;
    if (!array) {
      if (!json_peek(parser, '"')) {
        json_position_error(
            parser, frame->first
                        ? "Expected property name or '}' in JSON"
                        : "Expected double-quoted property name in JSON");
        return TSV_EXCEPTION;
      }
      key = json_read_string(parser);
      if (!key)
        return TSV_EXCEPTION;
      json_skip_space(parser);
      if (!json_eat(parser, ':')) {
        json_position_error(parser, "Expected ':' after property name in JSON");
        return TSV_EXCEPTION;
      }
    }
    frame->first = false;
    if (json_read_value(parser, frame->value, key, frame->record) ==
        TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
  json_skip_space(parser);
  if (parser->at != parser->text->len) {
    json_position_error(parser,
                        "Unexpected non-whitespace character after JSON");
    return TSV_EXCEPTION;
  }
  return root;
}

static const json_record *json_child_record(const json_parser *parser,
                                            const json_record *parent,
                                            tsstr *key, uint32_t index) {
  if (!parent)
    return NULL;
  if (!key)
    return index < parent->count
               ? &parser->records[parent->children[index].record]
               : NULL;
  uint32_t first = 0, last = parent->count;
  while (first < last) {
    uint32_t mid = first + (last - first) / 2;
    if (str_cmp(parent->children[mid].key, key) < 0)
      first = mid + 1;
    else
      last = mid;
  }
  return first < parent->count && str_eq(parent->children[first].key, key)
             ? &parser->records[parent->children[first].record]
             : NULL;
}

static bool json_create_data(tsv value, tsstr *key, tsv data) {
  tsobject *obj = object_storage(value);
  double numeric;
  if (is_typed_array(obj) && binary_numeric_key(key, &numeric)) {
    tsview *view = (tsview *)obj;
    return !binary_valid_index(view, numeric) ||
           typed_array_write(view, numeric, data);
  }
  uint64_t slot = own_slot(obj, key);
  if (slot == MISSING_SLOT ? obj->properties.nonextensible
                           : !(slot_flags(obj, slot) & CONFIGURABLE))
    return true;
  if (is_array(value)) {
    uint32_t index = array_index(key);
    if (index != UINT32_MAX) {
      tsarray *array = (tsarray *)obj;
      if (index < array->length || !array->length_readonly)
        element_define(array, key, index, data);
      return true;
    }
  }
  if (slot != MISSING_SLOT && slot_flags(obj, slot) & MAPPED) {
    tsv *mapped = (tsv *)(uintptr_t)obj->properties.slots[slot];
    *mapped = data;
    return true;
  }
  define(obj, key, data, DATA_PROPERTY);
  return true;
}

static bool json_check_depth(uint32_t depth) {
  if (depth < 4096)
    return true;
  static const char message[] = "Maximum call stack size exceeded";
  tsllvm_rt_throw_error("RangeError", 10, message, sizeof message - 1);
  return false;
}

static tsv json_revive(const json_parser *parser, tsv reviver, tsv holder,
                       tsstr *key, const json_record *record, uint32_t depth) {
  if (!json_check_depth(depth))
    return TSV_EXCEPTION;
  tsv value = get_property(holder, key);
  if (value == TSV_EXCEPTION)
    return value;
  if (record && !same_value(record->value, value))
    record = NULL;
  if (is_object(value)) {
    bool array = is_array(value);
    uint32_t count;
    tsorderedkey *keys = NULL;
    if (array)
      count = ((tsarray *)as_object(value))->length;
    else
      keys = ordered_keys(object_storage(value), true, &count);
    for (uint32_t i = 0; i < count; i++) {
      tsstr *child = array ? num_to_str(i) : keys[i].key;
      if (symbol_key(child))
        continue;
      const json_record *original =
          json_child_record(parser, record, array ? NULL : child, i);
      tsv replacement =
          json_revive(parser, reviver, value, child, original, depth + 1);
      if (replacement == TSV_EXCEPTION) {
        free(keys);
        return replacement;
      }
      if (replacement == TSV_UNDEFINED)
        tsllvm_rt_object_delete(value, from_str(child), false);
      else if (!json_create_data(value, child, replacement)) {
        free(keys);
        return TSV_EXCEPTION;
      }
    }
    free(keys);
  }

  tsv context = object_new(object_prototype, TSV_HEAP_OBJECT);
  if (record && !is_object(value)) {
    tsstr *source = json_string(parser->text->units + record->start,
                                record->end - record->start);
    define(as_object(context), json_source_key(), from_str(source),
           DATA_PROPERTY);
  }
  tsv args[] = {from_str(key), value, context};
  return as_function(reviver)->code(reviver, holder, args, 3, TSV_UNDEFINED);
}

static tsv json_parse(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsstr *text = to_string(tsllvm_rt_arg(args, n, 0));
  if (!text)
    return TSV_EXCEPTION;
  init_intrinsics();
  tsv reviver = tsllvm_rt_arg(args, n, 1);
  json_parser parser = {.text = text, .collect_source = is_function(reviver)};
  tsv result = json_read_document(&parser);
  free(parser.stack);
  if (result != TSV_EXCEPTION && parser.collect_source) {
    tsv holder = object_new(object_prototype, TSV_HEAP_OBJECT);
    define(as_object(holder), json_root_key(), result, DATA_PROPERTY);
    result = json_revive(&parser, reviver, holder, json_root_key(),
                         &parser.records[0], 0);
  }
  for (uint32_t i = 0; i < parser.record_count; i++)
    free(parser.records[i].children);
  free(parser.records);
  return result;
}

static tsv json_raw(tsv self, tsv receiver, const tsv *args, uint64_t n,
                    NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsstr *text = to_string(tsllvm_rt_arg(args, n, 0));
  if (!text)
    return TSV_EXCEPTION;
  json_parser parser = {.text = text};
  if (text->len) {
    if (json_read_token(&parser, false) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    if (parser.at == text->len) {
      tsv object = object_new(TSV_NULL, TSV_HEAP_OBJECT);
      tsobject *storage = as_object(object);
      define(storage, json_raw_key(), from_str(text), ENUMERABLE);
      storage->properties.raw_json = true;
      storage->properties.nonextensible = true;
      return object;
    }
  }
  static const char message[] = "Invalid value for JSON.rawJSON";
  tsllvm_rt_throw_error("SyntaxError", 11, message, sizeof message - 1);
  return TSV_EXCEPTION;
}

static bool json_is_raw_value(tsv value) {
  return is_object(value) && as_object(value)->properties.raw_json;
}

static tsv json_is_raw(tsv self, tsv receiver, const tsv *args, uint64_t n,
                       NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return from_bool(json_is_raw_value(tsllvm_rt_arg(args, n, 0)));
}
