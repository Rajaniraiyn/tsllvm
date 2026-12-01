// WHATWG form-encoded query lists with Node's Web IDL surface.
typedef struct {
  tsstr *name;
  tsstr *value;
} tsquery_pair;

typedef struct {
  tsobject object;
  tsquery_pair *pairs;
  size_t length;
  size_t capacity;
  tsstr *serialized;
} tsquery_params;

typedef enum { QUERY_ENTRIES, QUERY_KEYS, QUERY_VALUES } tsquery_iteration;

typedef struct {
  tsobject object;
  tsquery_params *params;
  size_t index;
  tsquery_iteration kind;
} tsquery_iterator;

#define QUERY_NATIVE(name)                                                     \
  static tsv name(tsv self __attribute__((unused)),                            \
                  tsv receiver __attribute__((unused)),                        \
                  const tsv *args __attribute__((unused)),                     \
                  uint64_t n __attribute__((unused)),                          \
                  tsv new_target __attribute__((unused)))

static tsstr *query_usv(tsv value) {
  tsstr *str = value == TSV_EXCEPTION ? NULL : to_string(value);
  if (!str)
    return NULL;
  for (uint32_t i = 0; i < str->len; ++i) {
    if (!is_lone_surrogate(str->units, str->len, i))
      continue;
    tsstr *result = str_alloc(str->len);
    memcpy(result->units, str->units, i * sizeof(uint16_t));
    for (; i < str->len; ++i)
      result->units[i] =
          is_lone_surrogate(str->units, str->len, i) ? 0xFFFD : str->units[i];
    return result;
  }
  return str;
}

static void query_push(tsquery_params *params, tsquery_pair pair) {
  if (params->length == params->capacity) {
    size_t capacity = params->capacity ? params->capacity * 2 : 8;
    tsquery_pair *pairs =
        heap_alloc_layout(capacity * sizeof *pairs, HEAP_LEAF);
    if (params->length)
      memcpy(pairs, params->pairs, params->length * sizeof *pairs);
    params->pairs = pairs;
    params->capacity = capacity;
  }
  params->pairs[params->length++] = pair;
  params->serialized = NULL;
}

static tsstr *query_decode(uint8_t *bytes, size_t length) {
  size_t out = 0;
  for (size_t i = 0; i < length; ++i) {
    uint8_t byte = bytes[i];
    if (byte == '%' && length - i >= 3) {
      int high = ascii_hex_value(bytes[i + 1]);
      int low = ascii_hex_value(bytes[i + 2]);
      if (high >= 0 && low >= 0) {
        bytes[out++] = (uint8_t)((high << 4) | low);
        i += 2;
        continue;
      }
    }
    bytes[out++] = byte == '+' ? ' ' : byte;
  }
  return decode_utf8(bytes, out);
}

static void query_parse(tsquery_params *params, tsstr *input) {
  uint8_t *bytes = xrealloc(NULL, 3 * (size_t)input->len + 1);
  size_t length = encode_units(input->units, input->len, (char *)bytes, true);
  size_t start = length && bytes[0] == '?' ? 1 : 0;
  while (start < length) {
    const uint8_t *amp = memchr(bytes + start, '&', length - start);
    size_t end = amp ? (size_t)(amp - bytes) : length;
    if (end != start) {
      const uint8_t *equals = memchr(bytes + start, '=', end - start);
      size_t split = equals ? (size_t)(equals - bytes) : end;
      tsstr *name = query_decode(bytes + start, split - start);
      size_t value_start = equals ? split + 1 : end;
      tsstr *value = query_decode(bytes + value_start, end - value_start);
      query_push(params, (tsquery_pair){name, value});
    }
    start = end + 1;
  }
  free(bytes);
}

static void query_encode(console_line *line, tsstr *str) {
  static const char hex[] = "0123456789ABCDEF";
  char *bytes = xrealloc(NULL, 3 * (size_t)str->len + 1);
  size_t length = encode_units(str->units, str->len, bytes, true);
  for (size_t i = 0; i < length; ++i) {
    uint8_t c = (uint8_t)bytes[i];
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        (c >= '0' && c <= '9') || c == '*' || c == '-' || c == '.' ||
        c == '_') {
      put_unit(line, c);
    } else if (c == ' ') {
      put_unit(line, '+');
    } else {
      put_unit(line, '%');
      put_unit(line, hex[c >> 4]);
      put_unit(line, hex[c & 15]);
    }
  }
  free(bytes);
}

static tsstr *query_serialized(tsquery_params *params) {
  if (params->serialized)
    return params->serialized;
  CONSOLE_LINE(line);
  for (size_t i = 0; i < params->length; ++i) {
    if (i)
      put_unit(&line, '&');
    query_encode(&line, params->pairs[i].name);
    put_unit(&line, '=');
    query_encode(&line, params->pairs[i].value);
  }
  return params->serialized = node_text_from_units(&line);
}

static tsv query_bad_tuple(void) {
  return node_error_ascii(
      "TypeError", "ERR_INVALID_TUPLE",
      "Each query pair must be an iterable [name, value] tuple");
}

static bool query_pair_from_value(tsv input, tsquery_pair *pair) {
  tsv array = is_array_exotic(input, "IsArray");
  if (array == TSV_EXCEPTION)
    return false;
  if (array == TSV_TRUE) {
    tsv length = get_property(input, ascii("length"));
    if (length == TSV_EXCEPTION)
      return false;
    if (!is_num(length) || to_d(length) != 2) {
      query_bad_tuple();
      return false;
    }
    pair->name = query_usv(indexed_get(input, 0, false));
    if (!pair->name)
      return false;
    pair->value = query_usv(indexed_get(input, 1, false));
    return pair->value != NULL;
  }
  tsv method = is_object(input) ? get_property(input, well_known_iterator())
                                : TSV_UNDEFINED;
  if (method == TSV_EXCEPTION)
    return false;
  if (!is_function(method)) {
    query_bad_tuple();
    return false;
  }
  tsiterator_record iterator;
  if (!iterator_open(&iterator, input, "pair is not iterable", 20))
    return false;
  size_t length = 0;
  for (;;) {
    tsv item = iterator_step(&iterator, true);
    if (item == TSV_EXCEPTION)
      return false;
    if (iterator.done)
      break;
    tsstr *converted = query_usv(item);
    if (!converted) {
      iterator_close_throw(&iterator, tsllvm_rt_take_exception());
      return false;
    }
    if (length == 0)
      pair->name = converted;
    else if (length == 1)
      pair->value = converted;
    ++length;
  }
  if (length == 2)
    return true;
  query_bad_tuple();
  return false;
}

static bool query_from_sequence(tsquery_params *params, tsv source) {
  tsiterator_record iterator;
  if (!iterator_open(&iterator, source, "init is not iterable", 20))
    return false;
  for (;;) {
    tsv input = iterator_step(&iterator, true);
    if (input == TSV_EXCEPTION)
      return false;
    if (iterator.done)
      return true;
    tsquery_pair pair;
    if (!query_pair_from_value(input, &pair)) {
      iterator_close_throw(&iterator, tsllvm_rt_take_exception());
      return false;
    }
    query_push(params, pair);
  }
}

static bool query_from_record(tsquery_params *params, tsv source) {
  tskeylist keys;
  if (!own_property_keys(source, &keys))
    return false;
  bool success = true, normalized = false;
  for (uint32_t i = 0; i < keys.count; ++i) {
    tsstr *key = keys.keys[i].key;
    unsigned flags;
    tsv descriptor = own_descriptor(source, key, &flags, NULL);
    if (descriptor == TSV_EXCEPTION) {
      success = false;
      break;
    }
    if (descriptor == TSV_FALSE || !(flags & ENUMERABLE))
      continue;
    tsstr *name = query_usv(from_key(key));
    tsstr *value = name ? query_usv(get_property(source, key)) : NULL;
    if (!value) {
      success = false;
      break;
    }
    normalized |= name != key;
    size_t slot = params->length;
    if (normalized)
      for (size_t j = 0; j < params->length; ++j)
        if (str_cmp(name, params->pairs[j].name) == 0) {
          slot = j;
          break;
        }
    if (slot == params->length)
      query_push(params, (tsquery_pair){name, value});
    else
      params->pairs[slot].value = value;
  }
  free(keys.keys);
  return success;
}

static tsquery_params *query_receiver(tsv receiver) {
  if (has_object_kind(receiver, TSV_HEAP_URL_PARAMS))
    return (tsquery_params *)as_object(receiver);
  node_error_ascii("TypeError", "ERR_INVALID_THIS",
                   "Value of \"this\" must be of type URLSearchParams");
  return NULL;
}

QUERY_NATIVE(query_call) {
  type_error(
      "Class constructor URLSearchParams cannot be invoked without 'new'");
  return TSV_EXCEPTION;
}

static tsv node_url_params_constructor(void);

static void init_node_url_params(void) { node_url_params_constructor(); }

QUERY_NATIVE(query_construct) {
  tsv proto = LAZY_CONSTRUCTOR_PROTOTYPE(new_target, url_params_prototype,
                                         init_node_url_params);
  if (proto == TSV_EXCEPTION)
    return proto;
  tsquery_params *params = heap_alloc_layout(sizeof *params, HEAP_URL_PARAMS);
  *params = (tsquery_params){0};
  tsv result = binary_box(&params->object, proto, TSV_HEAP_URL_PARAMS);
  tsv input = array_argument(args, n, 0);
  if (input == TSV_UNDEFINED)
    return result;
  if (!is_object(input)) {
    tsstr *query = query_usv(input);
    if (!query)
      return TSV_EXCEPTION;
    query_parse(params, query);
    return result;
  }
  tsv method = get_property(input, well_known_iterator());
  if (method == TSV_EXCEPTION)
    return method;
  tsv own_method = get_property(result, well_known_iterator());
  if (own_method == TSV_EXCEPTION)
    return own_method;
  if (method == own_method && has_object_kind(input, TSV_HEAP_URL_PARAMS)) {
    tsquery_params *other = (tsquery_params *)as_object(input);
    for (size_t i = 0; i < other->length; ++i)
      query_push(params, other->pairs[i]);
    params->serialized = other->serialized;
    return result;
  }
  if (nullish(method))
    return query_from_record(params, input) ? result : TSV_EXCEPTION;
  if (!is_function(method))
    return node_error_ascii("TypeError", "ERR_ARG_NOT_ITERABLE",
                            "Query pairs must be iterable");
  return query_from_sequence(params, input) ? result : TSV_EXCEPTION;
}

typedef enum {
  QUERY_APPEND,
  QUERY_DELETE,
  QUERY_GET,
  QUERY_GET_ALL,
  QUERY_HAS,
  QUERY_SET
} tsquery_operation;

static tsv query_update(tsquery_params *params, tsquery_operation op,
                        tsstr *name, tsstr *value) {
  size_t write = 0;
  bool found = false;
  for (size_t i = 0; i < params->length; ++i) {
    tsquery_pair pair = params->pairs[i];
    if (str_cmp(name, pair.name) == 0) {
      if (op == QUERY_SET) {
        if (found)
          continue;
        found = true;
        pair.value = value;
      } else if (!value || str_cmp(value, pair.value) == 0) {
        continue;
      }
    }
    params->pairs[write++] = pair;
  }
  params->length = write;
  if (op == QUERY_SET && !found)
    query_push(params, (tsquery_pair){name, value});
  params->serialized = NULL;
  return TSV_UNDEFINED;
}

static tsv query_operate(tsv receiver, const tsv *args, uint64_t count,
                         tsquery_operation op) {
  tsquery_params *params = query_receiver(receiver);
  if (!params)
    return TSV_EXCEPTION;
  bool requires_value = op == QUERY_APPEND || op == QUERY_SET;
  if (count < (requires_value ? 2U : 1U))
    return node_error_ascii(
        "TypeError", "ERR_MISSING_ARGS",
        requires_value
            ? "The \"name\" and \"value\" arguments must be specified"
            : "The \"name\" argument must be specified");
  tsstr *name = query_usv(args[0]);
  if (!name)
    return TSV_EXCEPTION;
  tsstr *value = NULL;
  if (requires_value || ((op == QUERY_DELETE || op == QUERY_HAS) && count > 1 &&
                         args[1] != TSV_UNDEFINED)) {
    value = query_usv(args[1]);
    if (!value)
      return TSV_EXCEPTION;
  }
  if (op == QUERY_APPEND) {
    query_push(params, (tsquery_pair){name, value});
    return TSV_UNDEFINED;
  }
  if (op == QUERY_SET || op == QUERY_DELETE)
    return query_update(params, op, name, value);
  tsv result = op == QUERY_GET_ALL ? tsllvm_rt_array_new()
               : op == QUERY_HAS   ? TSV_FALSE
                                   : TSV_NULL;
  for (size_t i = 0; i < params->length; ++i) {
    tsquery_pair pair = params->pairs[i];
    if (str_cmp(name, pair.name) != 0)
      continue;
    if (op == QUERY_GET)
      return from_str(pair.value);
    if (op == QUERY_HAS) {
      if (!value || str_cmp(value, pair.value) == 0)
        return TSV_TRUE;
    } else {
      tsllvm_rt_array_append(result, from_str(pair.value));
    }
  }
  return result;
}

#define QUERY_OPERATION(name, mode)                                            \
  QUERY_NATIVE(query_##name) { return query_operate(receiver, args, n, mode); }
QUERY_OPERATION(append, QUERY_APPEND)
QUERY_OPERATION(delete, QUERY_DELETE)
QUERY_OPERATION(get, QUERY_GET)
QUERY_OPERATION(getAll, QUERY_GET_ALL)
QUERY_OPERATION(has, QUERY_HAS)
QUERY_OPERATION(set, QUERY_SET)
#undef QUERY_OPERATION

QUERY_NATIVE(query_size) {
  tsquery_params *params = query_receiver(receiver);
  return params ? from_d((double)params->length) : TSV_EXCEPTION;
}

QUERY_NATIVE(query_toString) {
  tsquery_params *params = query_receiver(receiver);
  return params ? node_string_or_exception(query_serialized(params))
                : TSV_EXCEPTION;
}

typedef struct {
  tsquery_pair pair;
  size_t index;
} tsquery_sort_entry;

static int query_sort_compare(const void *left, const void *right) {
  const tsquery_sort_entry *a = left, *b = right;
  int order = str_cmp(a->pair.name, b->pair.name);
  return order ? order : (a->index > b->index) - (a->index < b->index);
}

QUERY_NATIVE(query_sort) {
  tsquery_params *params = query_receiver(receiver);
  if (!params)
    return TSV_EXCEPTION;
  if (params->length > 1) {
    tsquery_sort_entry *entries =
        xrealloc(NULL, params->length * sizeof *entries);
    for (size_t i = 0; i < params->length; ++i)
      entries[i] = (tsquery_sort_entry){params->pairs[i], i};
    qsort(entries, params->length, sizeof *entries, query_sort_compare);
    for (size_t i = 0; i < params->length; ++i)
      params->pairs[i] = entries[i].pair;
    free(entries);
    params->serialized = NULL;
  }
  return TSV_UNDEFINED;
}

QUERY_NATIVE(query_forEach) {
  tsquery_params *params = query_receiver(receiver);
  if (!params)
    return TSV_EXCEPTION;
  tsv callback = array_argument(args, n, 0);
  if (!is_function(callback))
    return node_invalid_type(
        "The \"callback\" argument must be of type function", callback);
  tsv this_arg = array_argument(args, n, 1);
  for (size_t i = 0; i < params->length; ++i) {
    tsquery_pair pair = params->pairs[i];
    tsv call = get_property(callback, ascii("call"));
    if (call == TSV_EXCEPTION)
      return call;
    if (!is_function(call))
      return type_error("callback.call is not a function");
    const tsv arguments[] = {this_arg, from_str(pair.value),
                             from_str(pair.name), receiver};
    if (enter_callable(call, callback, arguments, 4, TSV_UNDEFINED) ==
        TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
  return TSV_UNDEFINED;
}

QUERY_NATIVE(query_next) {
  if (!has_object_kind(receiver, TSV_HEAP_URL_PARAMS_ITERATOR))
    return node_error_ascii(
        "TypeError", "ERR_INVALID_THIS",
        "Value of \"this\" must be of type URLSearchParamsIterator");
  tsquery_iterator *it = (tsquery_iterator *)as_object(receiver);
  bool done = it->index >= it->params->length;
  tsv value = TSV_UNDEFINED;
  if (!done) {
    tsquery_pair pair = it->params->pairs[it->index++];
    if (it->kind == QUERY_ENTRIES) {
      value = tsllvm_rt_array_new();
      tsllvm_rt_array_append(value, from_str(pair.name));
      tsllvm_rt_array_append(value, from_str(pair.value));
    } else {
      value = from_str(it->kind == QUERY_KEYS ? pair.name : pair.value);
    }
  }
  tsv result = object_new(object_prototype, TSV_HEAP_OBJECT);
  define(as_object(result), key_done(), from_bool(done), DATA_PROPERTY);
  define(as_object(result), key_value(), value, DATA_PROPERTY);
  return result;
}

static tsv query_iterate(tsv receiver, tsquery_iteration kind) {
  tsquery_params *params = query_receiver(receiver);
  if (!params)
    return TSV_EXCEPTION;
  if (!REALM_STATE(url_params_iterator_prototype)) {
    init_iterator_intrinsics();
    tsv prototype = object_new(builtin_IteratorPrototype, TSV_HEAP_OBJECT);
    define(as_object(prototype), key_next(), native(query_next, "next", 0),
           DATA_PROPERTY);
    define(as_object(prototype), well_known_toStringTag(),
           from_str(ascii("URLSearchParams Iterator")), CONFIGURABLE);
    REALM_STATE(url_params_iterator_prototype) = prototype;
  }
  tsquery_iterator *iterator =
      heap_alloc_layout(sizeof *iterator, HEAP_URL_PARAMS_ITERATOR);
  *iterator = (tsquery_iterator){.params = params, .kind = kind};
  return binary_box(&iterator->object,
                    REALM_STATE(url_params_iterator_prototype),
                    TSV_HEAP_URL_PARAMS_ITERATOR);
}

QUERY_NATIVE(query_entries) { return query_iterate(receiver, QUERY_ENTRIES); }
QUERY_NATIVE(query_keys) { return query_iterate(receiver, QUERY_KEYS); }
QUERY_NATIVE(query_values) { return query_iterate(receiver, QUERY_VALUES); }

#undef QUERY_NATIVE

static tsv node_url_params_constructor(void) {
  if (REALM_STATE(url_params_constructor))
    return REALM_STATE(url_params_constructor);
  tsv constructor =
      builtin_constructor(query_call, query_construct, "URLSearchParams", 0, 0);
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  REALM_STATE(url_params_constructor) = constructor;
  REALM_STATE(url_params_prototype) = prototype;
  define(as_object(constructor), key_prototype(), prototype, 0);
  define(as_object(prototype), key_constructor(), constructor,
         WRITABLE | CONFIGURABLE);
  tsaccessor *size = heap_alloc_layout(sizeof *size, HEAP_ACCESSOR);
  *size = (tsaccessor){native(query_size, "get size", 0), TSV_UNDEFINED};
  define(as_object(prototype), ascii("size"), (uintptr_t)size,
         ACCESSOR | ENUMERABLE | CONFIGURABLE);
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define NODE_URL_PARAM_METHOD(name, arity)                                     \
  define(as_object(prototype), ascii(#name),                                   \
         native(query_##name, #name, arity), DATA_PROPERTY);
#include "tsllvm_intrinsics.def"
#undef NODE_URL_PARAM_METHOD
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("URLSearchParams")), CONFIGURABLE);
  define(as_object(prototype), well_known_iterator(),
         get_property(prototype, ascii("entries")), WRITABLE | CONFIGURABLE);
  return constructor;
}
